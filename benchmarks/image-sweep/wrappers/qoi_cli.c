/* qoi_cli encode in.ppm out.qoi | decode in.qoi out.ppm  -- reference phoboslab/qoi */
#define QOI_IMPLEMENTATION
#include "qoi.h"
#include "ppm_io.h"
int main(int argc, char **argv) {
  if (argc != 4) ppm_die("usage: qoi_cli encode|decode IN OUT", NULL);
  if (!strcmp(argv[1], "encode")) {
    uint32_t w, h; uint8_t *own;
    const uint8_t *px = read_ppm(argv[2], &w, &h, &own);
    qoi_desc d = {w, h, 3, QOI_SRGB};
    int len = 0;
    void *enc = qoi_encode(px, &d, &len);
    if (!enc) ppm_die("qoi_encode failed", NULL);
    write_file(argv[3], enc, (size_t)len);
  } else if (!strcmp(argv[1], "decode")) {
    size_t n; uint8_t *b = read_file(argv[2], &n);
    qoi_desc d;
    uint8_t *px = (uint8_t *)qoi_decode(b, (int)n, &d, 3);
    if (!px) ppm_die("qoi_decode failed", argv[2]);
    write_ppm(argv[3], d.width, d.height, px);
  } else ppm_die("unknown mode", argv[1]);
  return 0;
}
