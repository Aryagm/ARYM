// Zpng CLI (catid/Zpng: RGB color filter + left delta + planar split + Zstd level 1)
#include "ppm_io.h"
#include "zpng.h"
int main(int argc, char **argv) {
  if (argc < 4) ppm_die("usage: zpng_cli encode|decode in out", NULL);
  if (!strcmp(argv[1], "encode")) {
    uint32_t w, h; uint8_t *own; const uint8_t *px = read_ppm(argv[2], &w, &h, &own);
    ZPNG_ImageData im; im.Buffer.Data = (unsigned char *)px; im.Buffer.Bytes = w * h * 3;
    im.BytesPerChannel = 1; im.Channels = 3; im.WidthPixels = w; im.HeightPixels = h; im.StrideBytes = w * 3;
    ZPNG_Buffer out = ZPNG_Compress(&im);
    if (!out.Data) ppm_die("zpng encode failed", argv[2]);
    write_file(argv[3], out.Data, out.Bytes); ZPNG_Free(&out);
  } else if (!strcmp(argv[1], "decode")) {
    size_t n; uint8_t *b = read_file(argv[2], &n);
    ZPNG_Buffer in; in.Data = b; in.Bytes = (unsigned)n;
    ZPNG_ImageData im = ZPNG_Decompress(in);
    if (!im.Buffer.Data || im.Channels != 3 || im.BytesPerChannel != 1) ppm_die("zpng decode failed", argv[2]);
    if (im.StrideBytes != im.WidthPixels * 3) ppm_die("unexpected stride", argv[2]);
    write_ppm(argv[3], im.WidthPixels, im.HeightPixels, im.Buffer.Data); ZPNG_Free(&im.Buffer);
  } else ppm_die("unknown mode", argv[1]);
  return 0;
}
