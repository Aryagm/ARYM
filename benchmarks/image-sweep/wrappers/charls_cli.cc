/* charls_cli encode in.ppm out.jls [none|hp1|hp2|hp3] | decode in.jls out.ppm
   team-charls/charls, lossless (NEAR=0), 8-bit, 3 components, sample-interleaved.
   hp1/hp2/hp3 = HP LOCO-I color transforms (non-ISO extension; marked in the APP8
   "mrfx" segment and inverted automatically by CharLS on decode). */
#include <charls/charls.hpp>
#include "ppm_io.h"
#include <vector>
int main(int argc, char **argv) {
  if (argc != 4 && argc != 5) ppm_die("usage: charls_cli encode IN OUT [none|hp1|hp2|hp3] | decode IN OUT", NULL);
  try {
    if (!strcmp(argv[1], "encode")) {
      uint32_t w, h; uint8_t *own;
      const uint8_t *px = read_ppm(argv[2], &w, &h, &own);
      charls::color_transformation ct = charls::color_transformation::none;
      if (argc == 5) {
        if (!strcmp(argv[4], "hp1")) ct = charls::color_transformation::hp1;
        else if (!strcmp(argv[4], "hp2")) ct = charls::color_transformation::hp2;
        else if (!strcmp(argv[4], "hp3")) ct = charls::color_transformation::hp3;
        else if (strcmp(argv[4], "none")) ppm_die("unknown transform", argv[4]);
      }
      charls::jpegls_encoder enc;
      enc.frame_info({w, h, 8, 3})
          .interleave_mode(charls::interleave_mode::sample)
          .near_lossless(0)
          .color_transformation(ct);
      std::vector<uint8_t> out(enc.estimated_destination_size());
      enc.destination(out);
      size_t len = enc.encode(px, (size_t)w * h * 3);
      write_file(argv[3], out.data(), len);
    } else if (!strcmp(argv[1], "decode") && argc == 4) {
      size_t n; uint8_t *b = read_file(argv[2], &n);
      charls::jpegls_decoder dec(b, n, true);
      const charls::frame_info fi = dec.frame_info();
      if (fi.bits_per_sample != 8 || fi.component_count != 3) ppm_die("only 8-bit 3-component JPEG-LS supported", NULL);
      if (dec.get_interleave_mode() == charls::interleave_mode::none) ppm_die("planar (ILV=none) output not supported", NULL);
      std::vector<uint8_t> px((size_t)fi.width * fi.height * 3);
      dec.decode(px);
      write_ppm(argv[3], fi.width, fi.height, px.data());
    } else ppm_die("bad arguments", NULL);
  } catch (const std::exception &e) {
    ppm_die("charls", e.what());
  }
  return 0;
}
