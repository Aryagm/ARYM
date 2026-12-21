/* flz_cli: reversible pixel filter + general-purpose LZ backend (liblz4 / libzstd).
   encode <in.ppm> <out.flz> <filter> <codec> <level>
     filter: raw  - interleaved RGB, no filter
             sub  - RGB->(R-G+128, G, B-G+128), planar, left delta (mod 256)
             med  - same colour transform, planar, LOCO-I/JPEG-LS MED predictor residual (mod 256)
     codec:  lz4 (level ignored, LZ4_compress_default), lz4hc (level 1..12), zstd (level 1..22)
   decode <in.flz> <out.ppm>
   Container: "FLZ1" u32le w, u32le h, u8 filter, u8 codec, u8 level, u8 0, then codec payload of w*h*3 bytes. */
#include "ppm_io.h"
#include "lz4.h"
#include "lz4hc.h"
#include "zstd.h"
enum { F_RAW, F_SUB, F_MED };
enum { C_LZ4, C_LZ4HC, C_ZSTD };
static int med(int a, int b, int c) { /* a=left b=up c=upleft */
  int mx = a > b ? a : b, mn = a < b ? a : b;
  return c >= mx ? mn : c <= mn ? mx : a + b - c;
}
static void fwd(const uint8_t *px, uint8_t *o, uint32_t w, uint32_t h, int f) {
  size_t N = (size_t)w * h;
  if (f == F_RAW) { memcpy(o, px, N * 3); return; }
  uint8_t *pl = malloc(N * 3);
  for (size_t i = 0; i < N; i++) {
    uint8_t r = px[3*i], g = px[3*i+1], b = px[3*i+2];
    pl[i] = g; pl[N + i] = (uint8_t)(r - g + 128); pl[2*N + i] = (uint8_t)(b - g + 128);
  }
  for (int c = 0; c < 3; c++) {
    const uint8_t *p = pl + c * N; uint8_t *q = o + c * N;
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) {
      size_t i = (size_t)y * w + x; int pred;
      int a = x ? p[i-1] : (y ? p[i-w] : 0), b = y ? p[i-w] : a, cc = (x && y) ? p[i-w-1] : b;
      pred = f == F_SUB ? a : med(a, b, cc);
      q[i] = (uint8_t)(p[i] - pred);
    }
  }
  free(pl);
}
static void inv(const uint8_t *res, uint8_t *px, uint32_t w, uint32_t h, int f) {
  size_t N = (size_t)w * h;
  if (f == F_RAW) { memcpy(px, res, N * 3); return; }
  uint8_t *pl = malloc(N * 3);
  for (int c = 0; c < 3; c++) {
    uint8_t *p = pl + c * N; const uint8_t *q = res + c * N;
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) {
      size_t i = (size_t)y * w + x; int pred;
      int a = x ? p[i-1] : (y ? p[i-w] : 0), b = y ? p[i-w] : a, cc = (x && y) ? p[i-w-1] : b;
      pred = f == F_SUB ? a : med(a, b, cc);
      p[i] = (uint8_t)(q[i] + pred);
    }
  }
  for (size_t i = 0; i < N; i++) {
    uint8_t g = pl[i];
    px[3*i] = (uint8_t)(pl[N+i] + g - 128); px[3*i+1] = g; px[3*i+2] = (uint8_t)(pl[2*N+i] + g - 128);
  }
  free(pl);
}
static void put32(uint8_t *p, uint32_t v) { p[0]=v; p[1]=v>>8; p[2]=v>>16; p[3]=v>>24; }
static uint32_t get32(const uint8_t *p) { return p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24; }
int main(int argc, char **argv) {
  if (argc >= 7 && !strcmp(argv[1], "encode")) {
    int f = !strcmp(argv[4], "raw") ? F_RAW : !strcmp(argv[4], "sub") ? F_SUB : !strcmp(argv[4], "med") ? F_MED : -1;
    int c = !strcmp(argv[5], "lz4") ? C_LZ4 : !strcmp(argv[5], "lz4hc") ? C_LZ4HC : !strcmp(argv[5], "zstd") ? C_ZSTD : -1;
    int lv = atoi(argv[6]);
    if (f < 0 || c < 0 || lv < 0 || lv > 22) ppm_die("bad filter/codec/level", NULL);
    uint32_t w, h; uint8_t *own; const uint8_t *px = read_ppm(argv[2], &w, &h, &own);
    size_t n = (size_t)w * h * 3;
    if (n > 0x7E000000u) ppm_die("image too large for lz4", NULL);
    uint8_t *res = malloc(n); fwd(px, res, w, h, f);
    size_t cap = c == C_ZSTD ? ZSTD_compressBound(n) : (size_t)LZ4_compressBound((int)n);
    uint8_t *out = malloc(16 + cap); size_t m;
    memcpy(out, "FLZ1", 4); put32(out+4, w); put32(out+8, h); out[12]=f; out[13]=c; out[14]=lv; out[15]=0;
    if (c == C_LZ4) m = LZ4_compress_default((char*)res, (char*)out+16, (int)n, (int)cap);
    else if (c == C_LZ4HC) m = LZ4_compress_HC((char*)res, (char*)out+16, (int)n, (int)cap, lv);
    else { m = ZSTD_compress(out+16, cap, res, n, lv); if (ZSTD_isError(m)) m = 0; }
    if (!m) ppm_die("compression failed", NULL);
    write_file(argv[3], out, 16 + m);
  } else if (argc >= 4 && !strcmp(argv[1], "decode")) {
    size_t n; uint8_t *b = read_file(argv[2], &n);
    if (n < 16 || memcmp(b, "FLZ1", 4)) ppm_die("not an FLZ1 file", argv[2]);
    uint32_t w = get32(b+4), h = get32(b+8); int f = b[12], c = b[13];
    if (!w || !h || w > 65535 || h > 65535 || f > F_MED || c > C_ZSTD) ppm_die("bad header", argv[2]);
    size_t raw = (size_t)w * h * 3; uint8_t *res = malloc(raw), *px = malloc(raw);
    if (c == C_ZSTD) { size_t r = ZSTD_decompress(res, raw, b+16, n-16); if (ZSTD_isError(r) || r != raw) ppm_die("zstd decode failed", argv[2]); }
    else { int r = LZ4_decompress_safe((char*)b+16, (char*)res, (int)(n-16), (int)raw); if (r < 0 || (size_t)r != raw) ppm_die("lz4 decode failed", argv[2]); }
    inv(res, px, w, h, f); write_ppm(argv[3], w, h, px);
  } else ppm_die("usage: flz_cli encode in out raw|sub|med lz4|lz4hc|zstd level | decode in out", NULL);
  return 0;
}
