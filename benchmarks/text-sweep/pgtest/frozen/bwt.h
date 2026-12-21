#pragma once
#include <libbsc.h>
#include <mutex>
namespace bwt {
constexpr int features = LIBBSC_DEFAULT_FEATURES;
static void init() {
  static std::once_flag f; static int rc;
  std::call_once(f, [] { rc = bsc_init(features); });
  if (rc != LIBBSC_NO_ERROR) throw runtime_error("libbsc initialization failed");
}
// Appends the BWT stream to out; no intermediate buffer.
static void encodeInto(const Bytes &input, Bytes &out, bool staticCoder) {
  init();
  size_t base = out.size();
  const Byte tag[4] = {'B', 'W', 'T', 1};
  out.insert(out.end(), tag, tag + 4);
  out.resize(base + 4 + input.size() + LIBBSC_HEADER_SIZE);
  Byte *dst = out.data() + base + 4;
  int n = bsc_compress(input.data(), dst, input.size(), LIBBSC_DEFAULT_LZPHASHSIZE,
                       LIBBSC_DEFAULT_LZPMINLEN, LIBBSC_BLOCKSORTER_BWT,
                       staticCoder ? LIBBSC_CODER_QLFC_STATIC : LIBBSC_CODER_QLFC_ADAPTIVE,
                       features);
  if (n == LIBBSC_NOT_COMPRESSIBLE) n = bsc_store(input.data(), dst, input.size(), features);
  if (n < 0) throw runtime_error("BWT encode failed");
  out.resize(base + 4 + n);
}
// Decodes straight from the container without copying the payload.
static Bytes decode(const Byte *in, size_t len) {
  init();
  int block, n;
  if (len < 4 + LIBBSC_HEADER_SIZE || in[0] != 'B' || in[1] != 'W' || in[2] != 'T' ||
      bsc_block_info(in + 4, LIBBSC_HEADER_SIZE, &block, &n, features) ||
      block != int(len - 4) || n <= 0 || n > (1 << 27))
    throw runtime_error("bad BWT block");
  Bytes out(n);
  if (bsc_decompress(in + 4, block, out.data(), n, features)) throw runtime_error("BWT decode failed");
  return out;
}
static Bytes code(const Bytes &input, bool dec) {
  if (dec) return decode(input.data(), input.size());
  Bytes out; encodeInto(input, out, false); return out;
}
} // namespace bwt
