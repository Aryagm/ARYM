// Rapid RGB: lift's predictor and contexts with a shorter binarization, a
// branchless range coder, an encoder split into vector, context and coding
// passes, and stripes scheduled longest first on three workers.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <zlib.h>
#if defined(__ARM_FEATURE_CRC32)
#include <arm_acle.h>
#endif
using namespace std;
using Byte = uint8_t;
using U = uint32_t;
using L = uint64_t;

static U crc(U c, const Byte *p, size_t n) {
#if defined(__ARM_FEATURE_CRC32)
  c = ~c;
  while (n && (uintptr_t(p) & 7)) {
    c = __crc32b(c, *p++);
    n--;
  }
  while (n >= 32) {
    L a, b, d, e;
    memcpy(&a, p, 8);
    memcpy(&b, p + 8, 8);
    memcpy(&d, p + 16, 8);
    memcpy(&e, p + 24, 8);
    c = __crc32d(c, a);
    c = __crc32d(c, b);
    c = __crc32d(c, d);
    c = __crc32d(c, e);
    p += 32;
    n -= 32;
  }
  while (n >= 8) {
    L a;
    memcpy(&a, p, 8);
    c = __crc32d(c, a);
    p += 8;
    n -= 8;
  }
  while (n--)
    c = __crc32b(c, *p++);
  return ~c;
#else
  while (n) {
    uInt k = uInt(min<size_t>(n, 1u << 30));
    c = crc32(c, p, k);
    p += k;
    n -= k;
  }
  return c;
#endif
}
struct Bin {
  uint16_t slow = 32768, fast = 32768;
};

// Range coder with carry propagation into the bytes already written.
// Renormalization shifts out every settled byte at once, without branches.
struct Encoder {
  L low = 0;
  U range = ~0u;
  Byte *out, *base, *cap;
  vector<Byte> buf;
  Encoder() {
    buf.resize(1 << 16);
    base = out = buf.data();
    cap = base + buf.size();
  }
  void reserve(size_t extra) {
    if (size_t(cap - out) >= extra)
      return;
    size_t pos = out - base;
    buf.resize(max(buf.size() * 2, pos + extra));
    base = buf.data();
    out = base + pos;
    cap = base + buf.size();
  }
  inline void code(Bin &m, int b) {
    U p = (3 * U(m.slow) + m.fast) >> 2;
    U bound = (range >> 16) * p;
    low += b ? 0 : bound;
    range = b ? bound : range - bound;
    if (__builtin_expect(low >> 32, 0)) {
      Byte *q = out - 1;
      while (*q == 255)
        *q-- = 0;
      ++*q;
      low &= 0xffffffffu;
    }
    int n = __builtin_clz(range) >> 3;
    U top = __builtin_bswap32(U(low));
    memcpy(out, &top, 4);
    out += n;
    low = (low << (8 * n)) & 0xffffffffu;
    range <<= 8 * n;
    m.slow += ((b << 16) - int(m.slow) + 64) >> 7;
    m.fast += ((b << 16) - int(m.fast) + 8) >> 4;
  }
  void finish() {
    U top = __builtin_bswap32(U(low));
    memcpy(out, &top, 4);
    out += 4;
    buf.resize(out - base);
  }
};

struct Decoder {
  U range = ~0u, x = 0;
  const Byte *in, *end;
  Decoder(const Byte *p, const Byte *e) : in(p), end(e) {
    if (p)
      for (int i = 0; i < 4; i++)
        x = (x << 8) | *in++;
  }
  inline int code(Bin &m) {
    U p = (3 * U(m.slow) + m.fast) >> 2;
    U bound = (range >> 16) * p;
    int b = x < bound;
    x -= b ? 0 : bound;
    range = b ? bound : range - bound;
    int n = __builtin_clz(range) >> 3;
    U next;
    memcpy(&next, in, 4);
    next = __builtin_bswap32(next);
    in += n;
    range <<= 8 * n;
    x = U((L(x) << (8 * n)) | (L(next) >> (32 - 8 * n)));
    m.slow += ((b << 16) - int(m.slow) + 64) >> 7;
    m.fast += ((b << 16) - int(m.fast) + 8) >> 4;
    return b;
  }
};

// Per activity context: magnitude class k (bit length of the folded residual)
// around a pivot, then the k-1 bits below the leading one with full prefix
// contexts.
struct Model {
  Bin ge, up[9], down[9];
  Bin mant[256];
};
static const int MB = sizeof(Model) / sizeof(Bin);
static const int GE = 0, UP = 1, DOWN = 10, MANT = 19;
static const int pivot[24] = {0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 3, 3,
                              4, 4, 5, 5, 6, 6, 6, 7, 7, 7, 7, 7};
static int recip[65];
static const U MAGIC = 0x05424752;
// Class decisions for pivot p and class k as (bin offset << 1 | bit), padded
// to 9.
static U classCode[9][9][9];
static int classCount[9][9];
static void tables() {
  for (int i = 1; i <= 64; i++)
    recip[i] = (65536 + i / 2) / i;
  for (int p = 0; p < 9; p++)
    for (int k = 0; k < 9; k++) {
      int n = 0;
      auto emit = [&](int off, int bit) {
        classCode[p][k][n++] = U(off) << 1 | bit;
      };
      if (p > 0)
        emit(GE, k >= p);
      if (p == 0 || k >= p) {
        for (int j = p; j < 8; j++) {
          emit(UP + j, k > j);
          if (k <= j)
            break;
        }
      } else {
        for (int j = p - 1; j > 0; j--) {
          emit(DOWN + j, k == j);
          if (k == j)
            break;
        }
      }
      classCount[p][k] = n;
    }
}

static inline int decodeSymbol(Decoder &rc, Model &m, int p) {
  int k;
  if (p == 0 || rc.code(m.ge)) {
    int j = p;
    while (j < 8 && rc.code(m.up[j]))
      j++;
    k = j;
  } else {
    int j = p - 1;
    while (j > 0 && !rc.code(m.down[j]))
      j--;
    k = j;
  }
  if (k <= 1)
    return k;
  int node = 1;
  Bin *t = m.mant + (1 << (k - 1)) - 2;
  for (int i = k - 2; i >= 0; i--)
    node = node * 2 + rc.code(t[node]);
  return node;
}

// Mean residual per context; the correction is kept ready for the next lookup.
struct Bias {
  int16_t sum = 0, count = 1, corr = 0;
  inline void learn(int e) {
    int t = sum + e, c = count + 1;
    t = c == 64 ? t / 2 : t;
    c = c == 64 ? 32 : c;
    sum = int16_t(t);
    count = int16_t(c);
    corr = int16_t((t * recip[c]) >> 16);
  }
};

template <bool dec>
static void plane(Byte *pix, int w, int h, vector<Byte> *stream,
                  const Byte *src, size_t srclen, size_t &used) {
  vector<Model> models(24);
  Bin *bins = &models[0].ge;
  vector<Bias> biases(24 * 64);
  int stride = w + 4;
  vector<int> row(3 * stride), errors(2 * stride);
  // Row terms that depend only on the two rows above.
  vector<int> aact(w), adiff(w), abase(w);
  vector<U> codes(size_t(w) * 17 + 16);
  vector<int> pred0(w), tex(w);
  Encoder enc;
  Decoder decd(src, src + srclen + 4);
  for (int y = 0; y < h; y++) {
    int *cur = &row[(y % 3) * stride + 2],
        *prev = &row[((y + 2) % 3) * stride + 2],
        *up = &row[((y + 1) % 3) * stride + 2];
    int *err = &errors[(y % 2) * stride + 2],
        *old = &errors[((y + 1) % 2) * stride + 2];
    cur[-2] = cur[-1] = prev[0];
    Byte *line = pix + size_t(y) * w;
    for (int x = 0; x < w; x++) {
      int b = prev[x], d = prev[x - 1], r = prev[x + 1];
      int px = abs(d - b) + abs(b - r),
          py = abs(b - up[x]) + abs(r - up[x + 1]);
      aact[x] = px + py + 3 * abs(old[x]) + abs(old[x + 1]) + abs(old[x - 1]);
      adiff[x] = py - px;
      abase[x] = 32 * b + 16 * (r - d) + 32;
    }
    if constexpr (!dec) {
      enc.reserve(size_t(w) * 64 + 64);
      for (int x = 0; x < w; x++)
        cur[x] = line[x];
      for (int x = 0; x < w; x++) {
        int a = cur[x - 1], c = cur[x - 2], b = prev[x], d = prev[x - 1],
            r = prev[x + 1];
        int t1 = abs(a - c), t2 = abs(d - a);
        aact[x] += t1 + t2;
        int delta = clamp(adiff[x] + t2 - t1, -32, 32);
        int pred = (32 * a + abase[x] + delta * (a - b)) >> 6;
        pred0[x] = pred;
        tex[x] = (a > pred) + 2 * (b > pred) + 4 * (d > pred) + 8 * (r > pred) +
                 16 * (c > pred) + 32 * (up[x] > pred);
      }
      U *q = codes.data();
      int ep = 0;
      for (int x = 0; x < w; x++) {
        int activity = aact[x] + 4 * abs(ep);
        int level = 31 - __builtin_clz(unsigned(activity + 1));
        int ctx = min(23, level * 2 + (((activity + 1) * 2 >> level) & 1));
        Bias &bias = biases[64 * ctx + tex[x]];
        int pred = clamp(pred0[x] + bias.corr, 0, 255);
        int e = int8_t(line[x] - pred);
        err[x] = e;
        ep = e;
        bias.learn(e);
        int s = 2 * abs(e) - (e < 0);
        int k = s ? 32 - __builtin_clz(unsigned(s)) : 0, p = pivot[ctx];
        U mbase = U(ctx * MB) << 1;
        const U *cc = classCode[p][k];
        for (int i = 0; i < 9; i++)
          q[i] = cc[i] + mbase;
        q += classCount[p][k];
        // Bits below the leading one; node before bit i is s >> (i + 1).
        U tbase = mbase + (U(MANT + (1 << (max(k, 1) - 1)) - 2) << 1);
        for (int i = 0; i < 7; i++) {
          int bi = max(k - 2 - i, 0);
          q[i] = tbase + (U(s >> (bi + 1)) << 1) + ((s >> bi) & 1);
        }
        q += max(k - 1, 0);
      }
      for (U *e = codes.data(); e < q; e++)
        enc.code(bins[*e >> 1], *e & 1);
    } else {
      if (decd.in > decd.end)
        throw runtime_error("truncated plane");
      int ep = 0;
      for (int x = 0; x < w; x++) {
        int a = cur[x - 1], c = cur[x - 2], b = prev[x], d = prev[x - 1],
            r = prev[x + 1];
        int t1 = abs(a - c), t2 = abs(d - a);
        int activity = aact[x] + t1 + t2 + 4 * abs(ep);
        int level = 31 - __builtin_clz(unsigned(activity + 1));
        int ctx = min(23, level * 2 + (((activity + 1) * 2 >> level) & 1));
        int delta = clamp(adiff[x] + t2 - t1, -32, 32);
        int pred = (32 * a + abase[x] + delta * (a - b)) >> 6;
        int texture = (a > pred) + 2 * (b > pred) + 4 * (d > pred) +
                      8 * (r > pred) + 16 * (c > pred) + 32 * (up[x] > pred);
        Bias &bias = biases[64 * ctx + texture];
        pred = clamp(pred + bias.corr, 0, 255);
        int s = decodeSymbol(decd, models[ctx], pivot[ctx]);
        int e = (s >> 1) ^ -(s & 1);
        int v = Byte(pred + e);
        cur[x] = v;
        line[x] = Byte(v);
        err[x] = e = int8_t(v - pred);
        ep = e;
        bias.learn(e);
      }
    }
    cur[-1] = cur[0];
    cur[w] = cur[w - 1];
  }
  if constexpr (!dec) {
    enc.finish();
    stream->swap(enc.buf);
  } else
    used = decd.in - src;
}

static void put(Byte *b, U x) {
  for (int i = 0; i < 4; i++)
    b[i] = Byte(x >> (8 * i));
}
static U get(const Byte *b) {
  return b[0] | b[1] << 8 | b[2] << 16 | U(b[3]) << 24;
}

static vector<Byte> readAll(const char *path) {
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    throw runtime_error("cannot open input");
  struct stat st;
  if (fstat(fd, &st) || st.st_size < 12 || st.st_size > 256ll * 1024 * 1024) {
    close(fd);
    throw runtime_error("invalid file size");
  }
  vector<Byte> b(size_t(st.st_size));
  size_t n = st.st_size, got = 0;
  while (got < n) {
    ssize_t r = read(fd, b.data() + got, n - got);
    if (r <= 0) {
      close(fd);
      throw runtime_error("read failed");
    }
    got += r;
  }
  close(fd);
  return b;
}
static void writeAll(const char *path, const Byte *p, size_t n) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0)
    throw runtime_error("cannot open output");
  while (n) {
    ssize_t r = write(fd, p, min<size_t>(n, 1 << 30));
    if (r <= 0) {
      close(fd);
      throw runtime_error("write failed");
    }
    p += r;
    n -= r;
  }
  if (close(fd))
    throw runtime_error("write failed");
}

// Runs f(0..2) on three workers, the calling thread being one of them.
template <class F> static void three(F f) {
  exception_ptr ex[3];
  auto run = [&](int i) {
    try {
      f(i);
    } catch (...) {
      ex[i] = current_exception();
    }
  };
  thread a(run, 1), b(run, 2);
  run(0);
  a.join();
  b.join();
  for (auto &e : ex)
    if (e)
      rethrow_exception(e);
}
// Runs tasks 0..count-1 in order of the list on three workers.
template <class F> static void pool(const vector<int> &order, F f) {
  atomic<size_t> next{0};
  atomic<bool> failed{false};
  three([&](int) {
    for (size_t i; !failed && (i = next++) < order.size();) {
      try {
        f(order[i]);
      } catch (...) {
        failed = true;
        throw;
      }
    }
  });
}
// Horizontal stripes per plane, so three workers stay busy although green costs
// more. Each extra stripe costs a few hundred bytes of model warmup, so small
// images get fewer.
static int stripes(U w, U h) {
  L n = L(w) * h;
  int s = n < 1500000 ? 2 : n < 6000000 ? 4 : 8;
  return int(max<L>(1, min<L>(s, h / 32)));
}
int main(int argc, char **argv) try {
  if (argc != 4 || (string(argv[1]) != "c" && string(argv[1]) != "d"))
    throw runtime_error("codec c|d input output");
  tables();
  bool dec = *argv[1] == 'd';
  vector<Byte> in = readAll(argv[2]);
  U w = 0, h = 0;
  size_t hl = 0;
  if (dec) {
    if (in.size() < 16 || get(in.data()) != MAGIC)
      throw runtime_error("invalid RGB archive");
    w = get(&in[4]);
    h = get(&in[8]);
  } else {
    // Canonical header "P6\n<w> <h>\n255\n" only.
    size_t i = 0;
    auto num = [&](char stop) {
      L v = 0;
      size_t s = i;
      while (i < in.size() && in[i] >= '0' && in[i] <= '9' && i - s < 6)
        v = v * 10 + (in[i++] - '0');
      if (i == s || (in[s] == '0') || i >= in.size() || in[i] != stop)
        throw runtime_error("expected canonical RGB8 PPM");
      i++;
      return v;
    };
    if (in[0] != 'P' || in[1] != '6' || in[2] != '\n')
      throw runtime_error("expected canonical RGB8 PPM");
    i = 3;
    L ww = num(' '), hh = num('\n');
    if (i + 4 > in.size() || memcmp(&in[i], "255\n", 4))
      throw runtime_error("expected canonical RGB8 PPM");
    hl = i + 4;
    if (ww > 65536 || hh > 65536)
      throw runtime_error("image dimensions out of range");
    w = U(ww);
    h = U(hh);
  }
  if (w == 0 || h == 0 || w > 65536 || h > 65536 || L(w) * h > 40000000)
    throw runtime_error("image dimensions out of range");
  string hdr = "P6\n" + to_string(w) + " " + to_string(h) + "\n255\n";
  size_t n = size_t(w) * h;
  vector<Byte> planes(3 * n);
  int S = stripes(w, h), T = 3 * S;
  vector<U> y0(S + 1);
  for (int j = 0; j <= S; j++)
    y0[j] = U(L(h) * j / S);
  size_t hsize = 16 + 4 * T;
  if (!dec) {
    if (in.size() != hl + 3 * n || hl != hdr.size())
      throw runtime_error("noncanonical PPM");
    const Byte *px = in.data() + hl;
    vector<vector<Byte>> streams(T);
    U part[3];
    size_t cut[4] = {0, in.size() / 3, 2 * in.size() / 3, in.size()};
    // Task t < T codes plane t / S stripe t % S; tasks T.. checksum the input.
    vector<int> order;
    for (int c : {1, 0, 2})
      for (int j = 0; j < S; j++)
        order.push_back(c * S + j);
    for (int k = 0; k < 3; k++)
      order.push_back(T + k);
    pool(order, [&](int t) {
      if (t >= T) {
        part[t - T] =
            crc(0, in.data() + cut[t - T], cut[t - T + 1] - cut[t - T]);
        return;
      }
      int c = t / S, j = t % S;
      size_t a = size_t(y0[j]) * w, e = size_t(y0[j + 1]) * w;
      Byte *dst = planes.data() + c * n;
      for (size_t i = a; i < e; i++) {
        const Byte *p = px + 3 * i;
        Byte r = p[0] - p[1] + 128;
        dst[i] = c == 0   ? r
                 : c == 1 ? p[1]
                          : Byte(p[2] - p[1] + 128 - ((r - 128) >> 1));
      }
      size_t used;
      plane<false>(dst + a, w, y0[j + 1] - y0[j], &streams[t], nullptr, 0,
                   used);
    });
    U sum = crc32_combine(crc32_combine(part[0], part[1], cut[2] - cut[1]),
                          part[2], cut[3] - cut[2]);
    size_t total = hsize;
    for (auto &st : streams)
      total += st.size();
    vector<Byte> out(total);
    put(&out[0], MAGIC);
    put(&out[4], w);
    put(&out[8], h);
    put(&out[12], sum);
    size_t pos = hsize;
    for (int t = 0; t < T; t++) {
      put(&out[16 + 4 * t], U(streams[t].size()));
      memcpy(&out[pos], streams[t].data(), streams[t].size());
      pos += streams[t].size();
    }
    writeAll(argv[3], out.data(), out.size());
  } else {
    if (in.size() < hsize)
      throw runtime_error("truncated archive");
    size_t pos = hsize;
    vector<size_t> off(T), len(T);
    for (int t = 0; t < T; t++) {
      len[t] = get(&in[16 + 4 * t]);
      if (len[t] < 4 || len[t] > in.size() - pos)
        throw runtime_error("truncated plane");
      off[t] = pos;
      pos += len[t];
    }
    if (pos != in.size())
      throw runtime_error("trailing data");
    // Longest streams first approximates the longest tasks first.
    vector<int> order(T);
    for (int t = 0; t < T; t++)
      order[t] = t;
    stable_sort(order.begin(), order.end(),
                [&](int a, int b) { return len[a] > len[b]; });
    pool(order, [&](int t) {
      int c = t / S, j = t % S;
      // Each stream gets private zero padding so a damaged stream cannot read
      // past it.
      vector<Byte> st(len[t] + 64 * size_t(w) + 64, 0);
      memcpy(st.data(), in.data() + off[t], len[t]);
      size_t used = 0;
      plane<true>(planes.data() + c * n + size_t(y0[j]) * w, w,
                  y0[j + 1] - y0[j], nullptr, st.data(), len[t], used);
      if (used != len[t])
        throw runtime_error("corrupt plane");
    });
    vector<Byte> out(hdr.size() + 3 * n);
    memcpy(out.data(), hdr.data(), hdr.size());
    Byte *px = out.data() + hdr.size();
    U part[3];
    size_t cut[4] = {0, n / 3, 2 * n / 3, n};
    three([&](int t) {
      const Byte *r = planes.data(), *g = r + n, *b = g + n;
      for (size_t i = cut[t]; i < cut[t + 1]; i++) {
        Byte gg = g[i], rr = r[i], bb = b[i] + ((rr - 128) >> 1);
        Byte *p = px + 3 * i;
        p[0] = rr + gg - 128;
        p[1] = gg;
        p[2] = bb + gg - 128;
      }
      size_t a = t ? hdr.size() + 3 * cut[t] : 0,
             e = hdr.size() + 3 * cut[t + 1];
      part[t] = crc(0, out.data() + a, e - a);
    });
    U sum =
        crc32_combine(crc32_combine(part[0], part[1], 3 * (cut[2] - cut[1])),
                      part[2], 3 * (cut[3] - cut[2]));
    if (sum != get(&in[12]))
      throw runtime_error("checksum mismatch");
    writeAll(argv[3], out.data(), out.size());
  }
  return 0;
} catch (const exception &e) {
  fprintf(stderr, "%s\n", e.what());
  return 1;
}
