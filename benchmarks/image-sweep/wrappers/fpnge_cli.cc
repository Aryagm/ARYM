/* fpnge_cli encode in.ppm out.png [level] | decode in.png out.ppm
   Encoder: veluca93/fpnge (default level 4 unless given). FPNGE is encode-only;
   decoding uses stb_image (any conforming PNG decoder gives identical pixels). */
#include "fpnge.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#include "ppm_io.h"
#include <vector>
int main(int argc, char **argv) {
  if (argc != 4 && argc != 5) ppm_die("usage: fpnge_cli encode IN OUT [level] | decode IN OUT", NULL);
  if (!strcmp(argv[1], "encode")) {
    uint32_t w, h; uint8_t *own;
    const uint8_t *px = read_ppm(argv[2], &w, &h, &own);
    int level = argc == 5 ? atoi(argv[4]) : FPNGE_COMPRESS_LEVEL_DEFAULT;
    FPNGEOptions o;
    FPNGEFillOptions(&o, level, FPNGE_CICP_NONE);
    std::vector<char> out(FPNGEOutputAllocSize(1, 3, w, h, &o));
    size_t len = FPNGEEncode(1, 3, px, w, (size_t)w * 3, h, out.data(), out.size(), &o);
    if (!len) ppm_die("FPNGEEncode failed", NULL);
    write_file(argv[3], out.data(), len);
  } else if (!strcmp(argv[1], "decode") && argc == 4) {
    size_t n; uint8_t *b = read_file(argv[2], &n);
    int w, h, c;
    uint8_t *px = stbi_load_from_memory(b, (int)n, &w, &h, &c, 3);
    if (!px) ppm_die("PNG decode failed", stbi_failure_reason());
    write_ppm(argv[3], (uint32_t)w, (uint32_t)h, px);
  } else ppm_die("bad arguments", NULL);
  return 0;
}
