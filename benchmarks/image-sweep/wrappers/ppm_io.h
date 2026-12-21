/* Canonical binary P6 (maxval 255) reader/writer shared by the baseline CLIs.
   Reader accepts any whitespace/comments in the header; writer always emits
   "P6\n<w> <h>\n255\n" followed by w*h*3 bytes. */
#ifndef PPM_IO_H
#define PPM_IO_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
static int ppm_die(const char *msg, const char *arg) {
  fprintf(stderr, "error: %s%s%s\n", msg, arg ? ": " : "", arg ? arg : "");
  exit(1);
}
static uint8_t *read_file(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) ppm_die("cannot open", path);
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *buf = (uint8_t *)malloc(n > 0 ? (size_t)n : 1);
  if (!buf || (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n)) ppm_die("read failed", path);
  fclose(f);
  *len = (size_t)n;
  return buf;
}
static void write_file(const char *path, const void *data, size_t len) {
  FILE *f = fopen(path, "wb");
  if (!f) ppm_die("cannot create", path);
  if (len && fwrite(data, 1, len, f) != len) ppm_die("write failed", path);
  if (fclose(f) != 0) ppm_die("close failed", path);
}
static int ppm_tok(const uint8_t *b, size_t n, size_t *p, unsigned long *v) {
  for (;;) {
    while (*p < n && (b[*p] == ' ' || b[*p] == '\t' || b[*p] == '\n' || b[*p] == '\r' || b[*p] == '\v' || b[*p] == '\f')) (*p)++;
    if (*p < n && b[*p] == '#') { while (*p < n && b[*p] != '\n') (*p)++; continue; }
    break;
  }
  if (*p >= n || b[*p] < '0' || b[*p] > '9') return 0;
  unsigned long x = 0;
  while (*p < n && b[*p] >= '0' && b[*p] <= '9') { x = x * 10 + (b[*p] - '0'); if (x > 1000000000UL) return 0; (*p)++; }
  *v = x;
  return 1;
}
/* Returns malloc'd buffer of RGB8 pixels (the whole file buffer is kept in *owner). */
static const uint8_t *read_ppm(const char *path, uint32_t *w, uint32_t *h, uint8_t **owner) {
  size_t n, p = 2;
  uint8_t *b = read_file(path, &n);
  unsigned long W, H, M;
  if (n < 2 || b[0] != 'P' || b[1] != '6') ppm_die("not a binary P6 file", path);
  if (!ppm_tok(b, n, &p, &W) || !ppm_tok(b, n, &p, &H) || !ppm_tok(b, n, &p, &M)) ppm_die("bad P6 header", path);
  if (M != 255) ppm_die("only maxval 255 (RGB8) supported", path);
  if (W == 0 || H == 0 || W > 65535 || H > 65535) ppm_die("unsupported dimensions", path);
  p++; /* single whitespace after maxval */
  if (p > n || n - p < (size_t)W * H * 3) ppm_die("truncated pixel data", path);
  *w = (uint32_t)W; *h = (uint32_t)H; *owner = b;
  return b + p;
}
static void write_ppm(const char *path, uint32_t w, uint32_t h, const uint8_t *rgb) {
  char hdr[64];
  int hl = snprintf(hdr, sizeof hdr, "P6\n%u %u\n255\n", w, h);
  size_t len = (size_t)hl + (size_t)w * h * 3;
  uint8_t *out = (uint8_t *)malloc(len);
  if (!out) ppm_die("out of memory", NULL);
  memcpy(out, hdr, (size_t)hl);
  memcpy(out + hl, rgb, (size_t)w * h * 3);
  write_file(path, out, len);
  free(out);
}
#ifdef __cplusplus
}
#endif
#endif
