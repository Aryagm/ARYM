#ifndef ROWS
#define ROWS 6
#endif
#ifndef SHIFT
#define SHIFT 25
#endif
// Each thread owns one file at a time. Clear all prediction state per stream.
#include <math.h>
#include <string.h>
typedef struct {
  int w[4096][8];
  int logit[4097], sigmoid[4097];
  UInt32 hist, shape;
  int x[8], row[6];
  unsigned short last[65536];
  unsigned key;
  unsigned long long history;
  unsigned char extra[131072];
  unsigned k2, k3;
} Predictor;
#define m (*state)
static void reset_model(Predictor *state) {
  memset(&m, 0, sizeof(m));
  for (int i = 0; i <= 4096; ++i) {
    m.logit[i] = (int)round(256 * log((i + .5) / (4096.5 - i)));
    m.sigmoid[i] = (int)round(16384 / (1 + exp((2048 - i) / 256.)));
  }
}
static void observe(Predictor *state, unsigned c) {
  m.last[m.key] = (unsigned short)((m.last[m.key] & 255) * 256 + c);
  m.extra[m.k2] = c;
  m.extra[65536 + m.k3] = c;
  m.history = m.history * 256 + c;
  m.k2 = ((unsigned)m.history & 0xffffffu) * 2654435761u >> 16;
  m.k3 = (m.history * 11400714819323198485ULL) >> 48;
  m.hist = m.hist * 256 + c;
  m.key = (m.hist * 2654435761u) >> 16;
  int letter = (c >= 97 && c <= 122);

  m.shape = m.shape * 4 + (letter ? 1 : c == 32 ? 2 : c == 10 ? 3 : 0);
}
static int clip(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static inline __attribute__((always_inline)) int
predict(Predictor *state, CPpmd8 *p, int pr, int sym, int freq, int multi) {
  CPpmd8_Context *ctx = p->MinContext;
  CPpmd8_Context *suf = Ppmd8_GetContext(p, ctx->Suffix);
  int suffix = 0, ns = 0, rank = 0;
  if (ctx->Suffix) {
    ns = suf->NumStats;
    if (ns) {
      CPpmd_State *s = Ppmd8_GetStats(p, suf);
      for (int i = 0; i <= ns && i < 8; i++) {
        if (s[i].Symbol == sym) {
          suffix = (s[i].Freq << 12) / suf->SummFreq;
          rank = 8 - i;
          break;
        }
      }
    } else {
      suffix = 4095;
      rank = 8;
    }
  }
  int base = m.logit[pr >> 2];
  m.x[0] = 256;
  m.x[1] = base;
  m.x[2] = m.logit[suffix + 1];
  int hit = ((m.last[m.key] & 255) == sym);
  int same = (m.last[m.key] >> 8) == sym;
  int near = m.extra[m.k2] == sym, far = m.extra[65536 + m.k3] == sym;
  m.x[3] = hit * 384 + same * 192 + near * 192 + far * 512;
  m.x[4] = clip(freq, 0, 16) * 32;
  m.x[5] = clip(ns, 0, 16) * 32;
  m.x[6] = clip(p->RunLength, 0, 16) * 32;
  m.x[7] = p->OrderFall * 64;
  m.row[0] = 3136 + multi * 256 + (pr >> 10) * 16 + clip(ns, 0, 15);
  m.row[1] = 64 + multi * 256 + sym;
  m.row[2] = 576 + multi * 256 + (m.hist & 255);
  m.row[3] = 1088 + multi * 1024 + (m.shape & 1023);
  m.row[5] = 3648 + multi * 128 + hit * 64 + same * 32 + near * 16 + far * 8 +
             clip(p->OrderFall, 0, 7);
  m.row[4] = multi * 32 + clip(p->OrderFall, 0, 31);
  typedef int vec __attribute__((vector_size(16)));
  vec v = {0}, z = {0};
  for (int i = 0; i < ROWS; i++) {
    vec a, b;
    memcpy(&a, m.w[m.row[i]], 16);
    memcpy(&b, m.w[m.row[i]] + 4, 16);
    v += a;
    z += b;
  }
  vec x, y;
  memcpy(&x, m.x, 16);
  memcpy(&y, m.x + 4, 16);
  vec r = (v >> 12) * x + (z >> 12) * y;
  int score = r[0] + r[1] + r[2] + r[3];
  return m.sigmoid[clip(2048 + base + (score >> (SHIFT - 12)), 0, 4096)];
}
static inline __attribute__((always_inline)) void learn(Predictor *state,
                                                        int pred, int y) {
  typedef int vec __attribute__((vector_size(16)));
  vec x, z;
  memcpy(&x, m.x, 16);
  memcpy(&z, m.x + 4, 16);
  int e = y * 16384 - pred;
  x = (x * e) >> 8;
  z = (z * e) >> 8;
  for (int i = 0; i < ROWS; i++) {
    vec a, b;
    memcpy(&a, m.w[m.row[i]], 16);
    memcpy(&b, m.w[m.row[i]] + 4, 16);
    a += x;
    b += z;
    vec lim = {33554432, 33554432, 33554432, 33554432};
    a = __builtin_elementwise_max(-lim, __builtin_elementwise_min(lim, a));
    b = __builtin_elementwise_max(-lim, __builtin_elementwise_min(lim, b));
    memcpy(m.w[m.row[i]], &a, 16);
    memcpy(m.w[m.row[i]] + 4, &b, 16);
  }
}
