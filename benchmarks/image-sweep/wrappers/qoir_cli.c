/* qoir_cli encode in.ppm out.qoir | decode in.qoir out.ppm -- nigeltao/qoir, lossless (lossiness 0),
   built-in LZ4 (QOIR default; official liblz4 not used). */
#define QOIR_IMPLEMENTATION
#include "qoir.h"
#include "ppm_io.h"
int main(int argc, char **argv) {
  if (argc != 4) ppm_die("usage: qoir_cli encode|decode IN OUT", NULL);
  if (!strcmp(argv[1], "encode")) {
    uint32_t w, h; uint8_t *own;
    const uint8_t *px = read_ppm(argv[2], &w, &h, &own);
    qoir_pixel_buffer pb;
    memset(&pb, 0, sizeof pb);
    pb.pixcfg.pixfmt = QOIR_PIXEL_FORMAT__RGB;
    pb.pixcfg.width_in_pixels = w;
    pb.pixcfg.height_in_pixels = h;
    pb.data = (uint8_t *)px;
    pb.stride_in_bytes = (size_t)w * 3;
    qoir_encode_options opts;
    memset(&opts, 0, sizeof opts);
    qoir_encode_result r = qoir_encode(&pb, &opts);
    if (r.status_message) ppm_die("qoir_encode", r.status_message);
    write_file(argv[3], r.dst_ptr, r.dst_len);
    free(r.owned_memory);
  } else if (!strcmp(argv[1], "decode")) {
    size_t n; uint8_t *b = read_file(argv[2], &n);
    qoir_decode_options opts;
    memset(&opts, 0, sizeof opts);
    opts.pixfmt = QOIR_PIXEL_FORMAT__RGB;
    qoir_decode_result r = qoir_decode(b, n, &opts);
    if (r.status_message) ppm_die("qoir_decode", r.status_message);
    qoir_pixel_buffer *pb = &r.dst_pixbuf;
    uint32_t w = pb->pixcfg.width_in_pixels, h = pb->pixcfg.height_in_pixels;
    uint8_t *rgb = (uint8_t *)malloc((size_t)w * h * 3);
    for (uint32_t y = 0; y < h; y++) memcpy(rgb + (size_t)y * w * 3, pb->data + (size_t)y * pb->stride_in_bytes, (size_t)w * 3);
    write_ppm(argv[3], w, h, rgb);
  } else ppm_die("unknown mode", argv[1]);
  return 0;
}
