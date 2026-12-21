#if defined(__aarch64__) && !defined(SCALAR)
#include <arm_neon.h>
#define ARYM_NEON
#endif
#include "common.h"
// The archive records its profile so that decoding needs no tuning flags.
enum Profile { Fast, Compact, Dense };
template <Profile mode> struct Model {
  static constexpr int N = mode == Fast ? 9 : 16, F = 2 * N + 4;
  static constexpr int BITS = 19;
  static constexpr int RATE = mode == Fast ? 21 : 22;
  static constexpr int gain = mode == Dense ? 12 : 13;
  static constexpr int groups = mode == Fast ? 2 : mode == Compact ? 6 : 6;
  struct Mixer {
    int16_t w[F]{};
  };
  static_assert(F == 36 && groups == 6);
#ifdef ARYM_NEON
  // All six models see the same features. Six times the largest absolute
  // weight fits in int16_t, so we can add before the widening multiply.
  static inline int score6(Mixer *const *m, const int16_t *x) {
    int32x4_t sum = vdupq_n_s32(0);
#pragma clang loop unroll(full)
    for (int j = 0; j < 32; j += 8) {
      int16x8_t a = vaddq_s16(vld1q_s16(m[0]->w + j), vld1q_s16(m[1]->w + j));
      int16x8_t b = vaddq_s16(vld1q_s16(m[2]->w + j), vld1q_s16(m[3]->w + j));
      int16x8_t c = vaddq_s16(vld1q_s16(m[4]->w + j), vld1q_s16(m[5]->w + j));
      auto w = vaddq_s16(a, vaddq_s16(b, c)), f = vld1q_s16(x + j);
      sum = vmlal_s16(sum, vget_low_s16(w), vget_low_s16(f));
      sum = vmlal_high_s16(sum, w, f);
    }
    int16x4_t tail = vdup_n_s16(0);
    for (int i = 0; i < 6; i++)
      tail = vadd_s16(tail, vld1_s16(m[i]->w + 32));
    return vaddvq_s32(vmlal_s16(sum, tail, vld1_s16(x + 32)));
  }
  static inline void train6(Mixer *const *m, const int16_t *x, int error) {
    const auto lo = vdupq_n_s16(-4096), hi = vdupq_n_s16(4096);
    int16x8_t delta[4];
#pragma clang loop unroll(full)
    for (int i = 0; i < 4; i++) {
      auto v = vld1q_s16(x + 8 * i);
      auto a = vmulq_n_s32(vmovl_s16(vget_low_s16(v)), error);
      auto b = vmulq_n_s32(vmovl_high_s16(v), error);
      delta[i] = vcombine_s16(vmovn_s32(vrshrq_n_s32(a, RATE)),
                              vmovn_s32(vrshrq_n_s32(b, RATE)));
    }
    auto d = vmovn_s32(
        vrshrq_n_s32(vmulq_n_s32(vmovl_s16(vld1_s16(x + 32)), error), RATE));
#pragma clang loop unroll(full)
    for (int i = 0; i < 6; i++) {
      auto *w = m[i]->w;
      for (int j = 0; j < 4; j++) {
        auto v = vaddq_s16(vld1q_s16(w + j * 8), delta[j]);
        vst1q_s16(w + j * 8, vminq_s16(hi, vmaxq_s16(lo, v)));
      }
      vst1_s16(w + 32, vmin_s16(vget_low_s16(hi),
                                vmax_s16(vget_low_s16(lo),
                                         vadd_s16(vld1_s16(w + 32), d))));
    }
  }
#else
  static inline int score6(Mixer *const *m, const int16_t *x) {
    int sum = 0;
    for (int i = 0; i < 6; i++)
      for (int j = 0; j < F; j++)
        sum += m[i]->w[j] * x[j];
    return sum;
  }
  static inline void train6(Mixer *const *m, const int16_t *x, int error) {
    for (int j = 0; j < F; j++) {
      int d = (error * x[j] + (1 << (RATE - 1))) >> RATE;
      for (int i = 0; i < 6; i++)
        m[i]->w[j] = clamp(m[i]->w[j] + d, -4096, 4096);
    }
  }
#endif
  Buffer<Bucket> table;
  Buffer<array<int, 34>> cal = Buffer<array<int, 34>>(mode == Fast ? 0 : 4096);
  Buffer<Mixer> mix;
  int prob[N][256];
  U word = 0, prev = 0, prev2 = 0;
  Buffer<U> match = Buffer<U>(1 << 16);
  const Bytes &text;
  U pos = 0, run = 0, ref = 0;

  L history = 0;
  U shape = 0, tail = 0;
  U mask;
  Model(const Bytes &data)
      : mix(mode == Fast      ? 512
            : mode == Compact ? 25088
                              : 86528),
        text(data) {
    size_t n = data.size();
    U size = 1 << 14;
    while (size < n * (n < 100000 ? 4 : 8) && size < (1 << BITS))
      size *= 2;
    if (n < 500000)
      size = min(size, 1u << 19);
    table.resize(size);
    mask = size - 1;
    for (auto &row : prob)
      for (int j = 0; j < 256; j++)
        row[j] = t.state[j].prior;
    for (auto &m : mix)
      for (int i = 0; i < N; i++)
        m.w[i] = 75;
  }
  Bucket *lookup(U h) {
    U v = hash32(h);
    uint16_t tag = 1 + (hash32(h ^ 0x12345678u) % 65535);
    Bucket *b = &table[v & mask];
    if (b->tag != tag) {
      Bucket *alt = &table[(v & mask) ^ 1];
      if (alt->tag == tag)
        return alt;
      if ((b->s[0] >> 4) + (b->s[0] & 15) > (alt->s[0] >> 4) + (alt->s[0] & 15))
        b = alt;

      Bucket *c = &table[(v & mask) ^ 2], *d = &table[(v & mask) ^ 3];
      if (c->tag == tag)
        return c;
      if (d->tag == tag)
        return d;
      auto priority = [](const Bucket *q) {
        return int(q->s[0] >> 4) + (q->s[0] & 15);
      };
      if (priority(c) < priority(b))
        b = c;
      if (priority(d) < priority(b))
        b = d;
      for (int i = 4; i < 8; i++) {
        auto *q = &table[(v & mask) ^ i];
        if (q->tag == tag)
          return q;
        if (priority(q) < priority(b))
          b = q;
      }

      *b = Bucket{tag, {}};
    }
    return b;
  }
  template <bool dec> Byte step(Byte input, Range &rc) {
    U h = history;
    U keys[16] = {0,
                  h & 255,
                  h & 65535,
                  h & 0xffffff,
                  h,
                  h ^ U(history >> 32 & 65535) * 37337,
                  h ^ U(history >> 32) * 37337,
                  word,
                  word ^ prev * 31337,
                  h & 0xff00ff,
                  h ^ U(history >> 32 & 255) * 37337,
                  word ^ prev2 * 31337,
                  h & 0xff00ffff,
                  shape,
                  (h & 65535) ^ (shape * 247),
                  tail};
    U &last = match[hash32(keys[5]) & ((1 << 16) - 1)];
    if (!run && pos >= 6 && last >= 6 &&
        equal(text.begin() + last - 6, text.begin() + last,
              text.begin() + pos - 6)) {
      ref = last;
      run = 6;
    }
    last = pos;
    int guess = run ? text[ref] : 0;
    int prefix = 1;
    for (int half = 0; half < 2; half++) {
      Bucket *context[N];
      for (int i = 0; i < N; i++)
        context[i] = lookup(keys[i] + i * 0x9e3779b9u + prefix * 0x85ebca77u);
      int node = 1;
      for (int k = 0; k < 4; k++) {
        int16_t x[F];
        int seen = 0;
#pragma clang loop unroll(full)
        for (int i = 0; i < N; i++) {
          Byte s = context[i]->s[node - 1];
          int p = prob[i][s];
          if (!s)
            p = 32768;
          x[i] = t.logit[p >> 4];
          x[N + i] = (p - 32768) >> 5;
          if ((s & 15) && (s >> 4))
            x[N + i] = 0;
          if (i < 7 && s)
            seen = i;
        }
        int expect = (guess >> (7 - half * 4 - k)) & 1;
        int sign = run ? (expect ? 1 : -1) : 0;
        x[F - 4] = sign * int(min(run * 40, 1800u));
        x[F - 3] = sign * 512;
        x[F - 2] = 256;
        x[F - 1] = ((h & 255) == 32) ? 256 : 0;
        // Each group learns one linear predictor per context, sharing a single
        // error.
        U ids[6] = {U(prefix),
                    U(256 + ((run ? 8 : 0) + seen) * 16 + node),
                    512 + (h & 255) * 16 + node,
                    4608 + (h & 15) * 256 + prefix,
                    8704 + ((h & 8191) ^ prefix),
                    8704 + 8192 + (shape & 31) * 256 + prefix};
        Mixer *models[6];
        for (int i = 0; i < 6; i++)
          models[i] = &mix[ids[i]];
        int score = score6(models, x);
        int z = clamp(score >> 12, -2048, 2048);
        int p = t.sigmoid[2048 + z];
        int adj = p;
        auto row = mode == Fast ? nullptr : cal[(h & 15) * 256 + prefix].data();
        int j = (z + 2048) >> 7, frac = z & 127;
        if constexpr (mode != Fast) {
          int correction = (row[j] * (128 - frac) + row[j + 1] * frac) >> 7;
          adj = clamp(p + correction, 1, 65535);
        }
        int y = rc.bit<dec>((input >> (7 - half * 4 - k)) & 1, adj);
        if constexpr (mode != Fast) {
          int diff = y * 65536 - adj;
          row[j] += ((128 - frac) * diff + 8192) >> 14;
          row[j + 1] += (frac * diff + 8192) >> 14;
        }
        if (expect != y)
          run = 0;
        int error = ((y * 65536 - p) * gain) >> 4;
        train6(models, x, error);
#pragma clang loop unroll(full)
        for (int i = 0; i < N; i++) {
          Byte &s = context[i]->s[node - 1];
          int &q = prob[i][s];
          q += (y * 65535 - q + (1 << (8 - 1))) >> 8;
          s = t.state[s].next[y];
        }
        node = node * 2 + y;
        prefix = prefix * 2 + y;
      }
    }
    ++pos;
    if (run) {
      ++ref;
      run = min(run + 1, 1000u);
    }
    Byte c = prefix & 255;
    history = history * 256 + c;
    shape = shape * 8 + (c == 32    ? 1
                         : c == 10  ? 2
                         : c == 1   ? 3
                         : lower(c) ? 4
                         : c > 127  ? 5
                                    : 6);
    tail = tail * 31 + c - (pos > 12 ? text[pos - 13] : 0) * 4001564289u;
    if (lower(c))
      word = word * 31 + c;
    else if (word) {
      prev2 = prev;
      prev = word;
      word = 0;
    }
    return c;
  }
};
template <Profile mode> static Bytes encode(Bytes &in) {
  U width = stride(in);
  U crc = check(in);
  Bytes f = width ? Bytes{} : fold(in);
  bool use = !f.empty() && f.size() <= in.size() * 2;
  auto &data = use ? f : in;
  if (data.size() > (1u << 28))
    throw runtime_error("oversize");
  if (use)
    Bytes{}.swap(in);
  Bytes out = {'S', 'R', 1, Byte(mode * 2 + use)};
  put(out, data.size());
  put(out, crc);
  if (width) {
    out[3] = 6;
    put(out, width);
  }
  Range rc{0, ~0u, 0, 0, out};
  if (width)
    raster<false>(data, width, rc);
  else {
    Model<mode> m(data);
    for (Byte c : data)
      m.template step<false>(c, rc);
  }
  for (int j = 3; j >= 0; j--)
    out.push_back(rc.lo >> (8 * j));
  return out;
}
template <Profile mode> static Bytes decode(Bytes &in) {
  if (in.size() < 16 || in[0] != 'S' || in[1] != 'R' || in[2] != 1 || in[3] > 6)
    throw runtime_error("bad header");
  U n = get(in, 4);
  if (n > (1u << 28))
    throw runtime_error("oversize");
  U width = in[3] == 6 ? get(in, 12) : 0;
  Range rc{0, ~0u, 0, width ? 16u : 12u, in};
  for (int i = 0; i < 4; i++)
    rc.x = rc.x * 256 + rc.read();
  Bytes data(n);
  if (in[3] == 6)
    raster<true>(data, width, rc);
  else {
    Model<mode> m(data);
    for (Byte &c : data)
      c = m.template step<true>(0, rc);
  }
  if (in[3] & 1)
    data = unfold(data);
  if (rc.pos != in.size() || check(data) != get(in, 8))
    throw runtime_error("bad archive");
  return data;
}
