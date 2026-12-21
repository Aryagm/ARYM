// Three independent RGB planes with the rANS coding of ARYM Lift residuals.
#include "common.h"
#include <future>
#include <sstream>
using namespace std;

#include "ans.h"
struct Bias {
  int sum = 0, count = 1;
  void learn(int e) {
    sum += e;
    if (++count == 64) {
      sum /= 2;
      count = 32;
    }
  }
};

template <bool dec>
void plane(Byte *pixels, int w, int h, int c, Bytes &stream) {
  ANS ans(stream, dec, w * h);
  vector<Bias> biases(24 * 64);
  int stride = w + 4;
  vector<int> row(3 * stride), errors(2 * stride);
  for (int y = 0; y < h; y++) {
    auto cur = &row[(y % 3) * stride + 2],
         prev = &row[((y + 2) % 3) * stride + 2],
         up = &row[((y + 1) % 3) * stride + 2];
    auto err = &errors[(y % 2) * stride + 2],
         old = &errors[((y + 1) % 2) * stride + 2];
    cur[-2] = cur[-1] = prev[0];
    for (int x = 0; x < w; x++) {
      int a = cur[x - 1], b = prev[x], d = prev[x - 1], r = prev[x + 1];
      int dx = abs(a - cur[x - 2]) + abs(d - b) + abs(b - r);
      int dy = abs(d - a) + abs(b - up[x]) + abs(r - up[x + 1]);
      int activity = dx + dy + 4 * abs(err[x - 1]) + 3 * abs(old[x]) +
                     abs(old[x + 1]) + abs(old[x - 1]);
      int level = 31 - __builtin_clz(unsigned(activity + 1));
      int ctx = min(23, level * 2 + (((activity + 1) * 2 >> level) & 1));
      int delta = clamp(dy - dx, -32, 32);
      int pred = (32 * (a + b) + delta * (a - b) + 16 * (r - d) + 32) >> 6;
      int med = clamp(a + b - d, min(a, b), max(a, b));
      pred = (pred + med + 1) >> 1;
      int texture = (a > pred) + 2 * (b > pred) + 4 * (d > pred) +
                    8 * (r > pred) + 16 * (cur[x - 2] > pred) +
                    32 * (up[x] > pred);
      Bias &bias = biases[64 * ctx + texture];
      pred = clamp(pred + bias.sum / bias.count, 0, 255);
      int idx = 3 * (y * w + x) + c;
      int e = 0;
      if constexpr (!dec)
        e = int8_t(pixels[idx] - pred);
      if constexpr (dec) {
        int symbol = ans.next(ctx);
        e = (symbol >> 1) ^ -(symbol & 1);
      } else
        ans.add(ctx, 2 * abs(e) - (e < 0));
      cur[x] = Byte(pred + e);
      err[x] = e;
      bias.learn(e);
      if constexpr (dec)
        pixels[idx] = cur[x];
    }
    cur[-1] = cur[0];
    cur[w] = cur[w - 1];
  }
  if constexpr (!dec)
    ans.finish();
  else if (ans.pos != stream.size() || ans.state != ANS::base)
    throw runtime_error("invalid stream");
}

int main(int argc, char **argv) try {
  if (argc != 4 || (string(argv[1]) != "c" && string(argv[1]) != "d"))
    throw runtime_error("codec c|d input output");
  bool dec = *argv[1] == 'd';
  ifstream f(argv[2], ios::binary | ios::ate);
  if (!f || f.tellg() < 12 || f.tellg() > 256 * 1024 * 1024)
    throw runtime_error("invalid file size");
  Bytes in(f.tellg()), out, pixels;
  f.seekg(0);
  f.read((char *)in.data(), in.size());
  if (!f)
    throw runtime_error("read failed");
  vector<Bytes> streams;
  U w = 0, h = 0, nb = 1;
  if (dec) {
    if (in.size() < 20 || get(in, 0) != 0x06424752)
      throw runtime_error("invalid RGB archive");
    w = get(in, 4);
    h = get(in, 8);
    nb = get(in, 16);
    if (nb < 1 || nb > 6 || nb > h)
      throw runtime_error("invalid band count");
    size_t pos = 20 + 12 * size_t(nb);
    if (pos > in.size())
      throw runtime_error("truncated header");
    streams.resize(3 * nb);
    for (U i = 0; i < 3 * nb; i++) {
      size_t n = get(in, 20 + 4 * i);
      if (n > in.size() - pos)
        throw runtime_error("truncated band");
      streams[i].assign(in.begin() + pos, in.begin() + pos + n);
      pos += n;
    }
    if (pos != in.size())
      throw runtime_error("trailing data");
  } else {
    istringstream head(
        string(in.begin(), in.begin() + min(size_t(64), in.size())));
    string tag;
    int depth;
    if (!(head >> tag >> w >> h >> depth) || tag != "P6" || depth != 255)
      throw runtime_error("expected RGB8 PPM");
  }
  if (w == 0 || h == 0 || w > 65536 || h > 65536 || L(w) * h > 40000000)
    throw runtime_error("image dimensions out of range");
  string hdr = "P6\n" + to_string(w) + " " + to_string(h) + "\n255\n";
  if (dec)
    pixels.resize(3 * w * h);
  U crc = 0;
  if (!dec) {
    if (in.size() != hdr.size() + 3 * w * h ||
        !equal(hdr.begin(), hdr.end(), in.begin()))
      throw runtime_error("noncanonical PPM");
    crc = check(in);
    Byte *pixels = in.data() + hdr.size();
    for (size_t i = 0; i < 3 * w * h; i += 3) {
      auto p = pixels + i;
      pixels[i] = p[0] - p[1] + 128;
      pixels[i + 1] = p[1];
      pixels[i + 2] = p[2] - p[1] + 128;
      // Remove shared green noise from the second difference channel.
      pixels[i + 2] -= (pixels[i] - 128) >> 1;
    }
  }
  if (!dec) {
    // Fixed band count keeps archives identical on every machine.
    nb = max<U>(1, min<U>(6, h / 512));
    streams.resize(3 * nb);
  }
  vector<future<void>> jobs;
  for (U i = 0; i < 3 * nb; i++) {
    int c = i / nb, b = i % nb;
    int y0 = L(h) * b / nb, y1 = L(h) * (b + 1) / nb;
    jobs.push_back(async(launch::async, [&, c, y0, y1, i] {
      (dec ? plane<true>
           : plane<false>)((dec ? pixels.data() : in.data() + hdr.size()) +
                               3 * w * y0,
                           w, y1 - y0, c, streams[i]);
    }));
  }
  for (auto &j : jobs)
    j.get();
  if (dec) {
    out.assign(hdr.begin(), hdr.end());
    for (size_t i = 0; i < pixels.size(); i += 3) {
      pixels[i + 2] += (pixels[i] - 128) >> 1;
      pixels[i] += pixels[i + 1] - 128;
      pixels[i + 2] += pixels[i + 1] - 128;
    }
    out.insert(out.end(), pixels.begin(), pixels.end());
    if (check(out) != get(in, 12))
      throw runtime_error("checksum mismatch");
  } else {
    put(out, 0x06424752);
    put(out, w);
    put(out, h);
    put(out, crc);
    put(out, nb);
    for (auto &s : streams)
      put(out, s.size());
  }
  ofstream dest(argv[3], ios::binary);
  dest.write((char *)out.data(), out.size());
  if (!dec)
    for (auto &s : streams)
      dest.write((char *)s.data(), s.size());
  dest.close();
  if (!dest)
    throw runtime_error("write failed");
  return 0;
} catch (const exception &e) {
  fprintf(stderr, "%s\n", e.what());
  return 1;
}
