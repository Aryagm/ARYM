// fpng CLI: encode <in.ppm> <out.png> [slower]; decode <in.png> <out.ppm>
#include "ppm_io.h"
#include "fpng.h"
#include <vector>
int main(int argc, char **argv) {
  if (argc < 4) ppm_die("usage: fpng_cli encode|decode in out [slower]", NULL);
  fpng::fpng_init();
  if (!strcmp(argv[1], "encode")) {
    uint32_t w, h; uint8_t *own; const uint8_t *px = read_ppm(argv[2], &w, &h, &own);
    uint32_t fl = (argc > 4 && !strcmp(argv[4], "slower")) ? fpng::FPNG_ENCODE_SLOWER : 0;
    std::vector<uint8_t> out;
    if (!fpng::fpng_encode_image_to_memory(px, w, h, 3, out, fl)) ppm_die("fpng encode failed", argv[2]);
    write_file(argv[3], out.data(), out.size());
  } else if (!strcmp(argv[1], "decode")) {
    size_t n; uint8_t *b = read_file(argv[2], &n);
    std::vector<uint8_t> out; uint32_t w, h, ch;
    int r = fpng::fpng_decode_memory(b, (uint32_t)n, out, w, h, ch, 3);
    if (r != fpng::FPNG_DECODE_SUCCESS) { fprintf(stderr, "error: fpng decode failed (%d)\n", r); return 1; }
    write_ppm(argv[3], w, h, out.data());
  } else ppm_die("unknown mode", argv[1]);
  return 0;
}
