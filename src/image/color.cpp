// Lossless RGB8 codec: reversible colour transform (G, R-G, B-G), gradient
// prediction with bias cancellation, and cross-plane context selection.
// Planes are coded in parallel threads, pipelined row by row so that the
// chroma planes can condition on the already-coded green residuals.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <zlib.h>
using namespace std;
using Byte = uint8_t;
using Bytes = vector<Byte>;
using U = uint32_t;
using L = uint64_t;

struct Range {
  U lo = 0, hi = ~0u, x = 0;
  size_t pos = 0;
  Bytes &buf;
  Byte read() {
    if (pos >= buf.size())
      throw runtime_error("truncated stream");
    return buf[pos++];
  }
  template <bool dec> int bit(int b, int p) {
    U mid = lo + ((L(hi - lo) * p) >> 16);
    if constexpr (dec)
      b = x <= mid;
    if (b)
      hi = mid;
    else
      lo = mid + 1;
    while ((lo ^ hi) < (1u << 24)) {
      if constexpr (dec)
        x = x * 256 + read();
      else
        buf.push_back(hi >> 24);
      lo <<= 8;
      hi = hi * 256 + 255;
    }
    return b;
  }
};
static void put(Bytes &b, U x) {
  for (int i = 0; i < 4; i++) {
    b.push_back(x & 255);
    x >>= 8;
  }
}
static U get(const Bytes &b, int o) {
  U x = 0;
  for (int i = 3; i >= 0; i--)
    x = x * 256 + b.at(o + i);
  return x;
}
static U check(const Bytes &b) { return crc32(0, b.data(), b.size()); }

struct Bin {
  int p = 32768, f = 32768, n = 0;
  template <bool dec> int code(Range &rc, int bit) {
    int q = clamp((f + 3 * p) >> 2, 64, 65535 - 64);
    int b = rc.bit<dec>(bit, q);
    static constexpr int rate[] = {1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 5,
                                   5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6,
                                   6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 8};
    int r = rate[n];
    if (n < 32)
      n++;
    p += ((b << 16) - p) >> r;
    f += ((b << 16) - f) >> min(r, 5);
    return b;
  }
};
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

constexpr int NCTX = 24;
constexpr int WL = 1 << 15;
static float wlut[WL];
static void initLut() {
  for (int i = 0; i < WL; i++) {
    float q = 1.0f / (i + 1.0f);
    wlut[i] = q * q;
  }
}
struct Shared {
  int w, h;
  vector<Byte> plane[3]; // transformed planes
  vector<int8_t> err[3]; // prediction residuals
  atomic<int> rows[3];
};

static inline void waitRows(Shared &s, int c, int need) {
  while (s.rows[c].load(memory_order_acquire) < need)
    this_thread::yield();
}

template <bool dec> void code(Shared &s, int c, Bytes &stream) {
  int w = s.w, h = s.h;
  Range rc{0, ~0u, 0, 0, stream};
  if constexpr (dec)
    for (int i = 0; i < 4; i++)
      rc.x = rc.x * 256 + rc.read();
  vector<array<Bin, 256>> models(NCTX);
  vector<Bias> biases(NCTX * 64 * 5);
  int stride = w + 4;
  vector<int> row(3 * stride), errors(2 * stride);
  constexpr int NP = 5;
  vector<int> perr(2 * NP * stride, 0);
  Byte *P = s.plane[c].data();
  int8_t *E = s.err[c].data();
  const int8_t *R0 = c > 0 ? s.err[0].data() : nullptr;
  const int8_t *R1 = c > 1 ? s.err[1].data() : nullptr;
  for (int y = 0; y < h; y++) {
    if (c > 0)
      waitRows(s, c - 1, y + 1);
    auto cur = &row[(y % 3) * stride + 2],
         prev = &row[((y + 2) % 3) * stride + 2],
         up = &row[((y + 1) % 3) * stride + 2];
    auto err = &errors[(y % 2) * stride + 2],
         old = &errors[((y + 1) % 2) * stride + 2];
    cur[-2] = cur[-1] = prev[0];
    int *pe = &perr[(y % 2) * NP * stride + 2 * NP],
        *po = &perr[((y + 1) % 2) * NP * stride + 2 * NP];
    for (int i = 0; i < NP; i++) {
      pe[-NP + i] = po[i];
      pe[-2 * NP + i] = po[i];
    }
    for (int x = 0; x < w; x++) {
      int idx = y * w + x;
      int a = cur[x - 1], b = prev[x], d = prev[x - 1], r = prev[x + 1];
      int dx = abs(a - cur[x - 2]) + abs(d - b) + abs(b - r);
      int dy = abs(d - a) + abs(b - up[x]) + abs(r - up[x + 1]);
      int activity = dx + dy + 4 * abs(err[x - 1]) + 3 * abs(old[x]) +
                     abs(old[x + 1]) + abs(old[x - 1]);
      // Cross-plane context: residual of the already-coded green (and R-G)
      // plane.
      int ref = 0;
      if (c > 0) {
        ref = R0[idx];
        if (c > 1)
          ref += 2 * R1[idx];
      }
      int delta = clamp(dy - dx, -32, 32);
      int ps[NP];
      ps[0] = (32 * (a + b) + delta * (a - b) + 16 * (r - d)) >> 2;
      ps[1] = (a + b - d) * 16;
      ps[2] = (a + r - b) * 16;
      ps[3] = (b + r - up[x + 1]) * 16;
      ps[4] = (a + r) * 8;
      float ws = 0, acc = 0;
      for (int i = 0; i < NP; i++) {
        int es = pe[(x - 1) * NP + i] + po[x * NP + i] + po[(x - 1) * NP + i] +
                 po[(x + 1) * NP + i] + pe[(x - 2) * NP + i];
        float wgt = wlut[min(es, WL - 1)];
        ws += wgt;
        acc += wgt * ps[i];
      }
      int p16 = int(acc / ws + 0.5f);
      int pred = (p16 + 8) >> 4;
      int level = 31 - __builtin_clz(unsigned(activity + 1));
      int ctx = min(NCTX - 1, level * 2 + (((activity + 1) * 2 >> level) & 1));
      int texture = (a > pred) + 2 * (b > pred) + 4 * (d > pred) +
                    8 * (r > pred) + 16 * (cur[x - 2] > pred) +
                    32 * (up[x] > pred);
      int rq = ref == 0 ? 2 : ref < 0 ? (ref < -2 ? 0 : 1) : (ref > 2 ? 4 : 3);
      Bias &bias = biases[(5 * ctx + rq) * 64 + texture];
      pred = clamp(pred + bias.sum / bias.count, 0, 255);
      int e = 0;
      if constexpr (!dec)
        e = int8_t(P[idx] - pred);
      int symbol = 2 * abs(e) - (e < 0), node = 1;
      auto &tree = models[ctx];
      for (int k = 7; k >= 0; k--)
        node = node * 2 + tree[node].code<dec>(rc, (symbol >> k) & 1);
      symbol = node - 256;
      e = (symbol >> 1) ^ -(symbol & 1);
      cur[x] = Byte(pred + e);
      {
        int v16 = 16 * cur[x];
        for (int i = 0; i < NP; i++)
          pe[x * NP + i] = abs(ps[i] - v16);
      }
      err[x] = e;
      E[idx] = int8_t(e);
      bias.learn(e);
      if constexpr (dec)
        P[idx] = cur[x];
    }
    cur[-1] = cur[0];
    cur[w] = cur[w - 1];
    s.rows[c].store(y + 1, memory_order_release);
  }
  if constexpr (!dec)
    for (int j = 3; j >= 0; j--)
      stream.push_back(rc.lo >> (8 * j));
  else if (rc.pos != stream.size())
    throw runtime_error("trailing bytes");
}

int main(int argc, char **argv) try {
  if (argc != 4 || (string(argv[1]) != "c" && string(argv[1]) != "d"))
    throw runtime_error("codec c|d input output");
  bool dec = *argv[1] == 'd';
  ifstream f(argv[2], ios::binary | ios::ate);
  if (!f || f.tellg() < 12 || f.tellg() > 256 * 1024 * 1024)
    throw runtime_error("invalid file size");
  Bytes in(f.tellg()), out;
  f.seekg(0);
  f.read((char *)in.data(), in.size());
  if (!f)
    throw runtime_error("read failed");
  array<Bytes, 3> streams;
  U w = 0, h = 0;
  size_t hdrlen = 0;
  if (dec) {
    if (in.size() < 28 || get(in, 0) != 0x02424752)
      throw runtime_error("invalid RGB archive");
    w = get(in, 4);
    h = get(in, 8);
    size_t pos = 28;
    for (int c = 0; c < 3; c++) {
      size_t n = get(in, 16 + 4 * c);
      if (n > in.size() - pos)
        throw runtime_error("truncated plane");
      streams[c].assign(in.begin() + pos, in.begin() + pos + n);
      pos += n;
    }
    if (pos != in.size())
      throw runtime_error("trailing data");
  } else {
    // Parse canonical "P6\n<w> <h>\n255\n".
    size_t p = 0;
    auto num = [&](char term) {
      U v = 0;
      size_t st = p;
      while (p < in.size() && in[p] >= '0' && in[p] <= '9' && p - st < 6)
        v = v * 10 + (in[p++] - '0');
      if (p == st || p >= in.size() || in[p] != term)
        throw runtime_error("expected RGB8 PPM");
      p++;
      return v;
    };
    if (in.size() < 3 || in[0] != 'P' || in[1] != '6' || in[2] != '\n')
      throw runtime_error("expected RGB8 PPM");
    p = 3;
    w = num(' ');
    h = num('\n');
    if (num('\n') != 255)
      throw runtime_error("expected RGB8 PPM");
    hdrlen = p;
  }
  if (w == 0 || h == 0 || w > 65536 || h > 65536 || L(w) * h > 40000000)
    throw runtime_error("image dimensions out of range");
  string hdr = "P6\n" + to_string(w) + " " + to_string(h) + "\n255\n";
  size_t n = size_t(w) * h;
  if (!dec && (hdrlen != hdr.size() || in.size() != hdr.size() + 3 * n ||
               !equal(hdr.begin(), hdr.end(), in.begin())))
    throw runtime_error("noncanonical PPM");
  initLut();
  Shared s;
  s.w = w;
  s.h = h;
  for (int c = 0; c < 3; c++) {
    s.plane[c].resize(n);
    s.err[c].resize(n);
    s.rows[c] = 0;
  }
  if (!dec) {
    const Byte *px = in.data() + hdr.size();
    for (size_t i = 0; i < n; i++) {
      Byte r = px[3 * i], g = px[3 * i + 1], b = px[3 * i + 2];
      s.plane[0][i] = g;
      s.plane[1][i] = r - g + 128;
      s.plane[2][i] = b - g + 128;
    }
  }
  string errs[3];
  auto work = [&](int c) {
    try {
      (dec ? code<true> : code<false>)(s, c, streams[c]);
    } catch (const exception &e) {
      errs[c] = e.what();
      s.rows[c].store(1 << 30);
    }
  };
  thread t0(work, 0), t1(work, 1);
  work(2);
  t0.join();
  t1.join();
  for (auto &e : errs)
    if (!e.empty())
      throw runtime_error(e);
  if (dec) {
    out.resize(hdr.size() + 3 * n);
    copy(hdr.begin(), hdr.end(), out.begin());
    Byte *px = out.data() + hdr.size();
    for (size_t i = 0; i < n; i++) {
      Byte g = s.plane[0][i];
      px[3 * i] = s.plane[1][i] + g - 128;
      px[3 * i + 1] = g;
      px[3 * i + 2] = s.plane[2][i] + g - 128;
    }
    if (check(out) != get(in, 12))
      throw runtime_error("checksum mismatch");
  } else {
    put(out, 0x02424752);
    put(out, w);
    put(out, h);
    put(out, check(in));
    for (auto &st : streams)
      put(out, st.size());
    for (auto &st : streams)
      out.insert(out.end(), st.begin(), st.end());
  }
  ofstream dest(argv[3], ios::binary);
  dest.write((char *)out.data(), out.size());
  dest.close();
  if (!dest)
    throw runtime_error("write failed");
  return 0;
} catch (const exception &e) {
  fprintf(stderr, "%s\n", e.what());
  return 1;
}
