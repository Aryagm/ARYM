#pragma once
#include <span>
#include "memory.h"
// Byte-wise case transform, online bit prediction and an integer range coder.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>
#include <zlib.h>
using namespace std;
using Byte = uint8_t;
using Bytes = Buffer<Byte>;
using U = uint32_t;
using L = uint64_t;

static bool upper(Byte c) { return c >= 'A' && c <= 'Z'; }
static bool lower(Byte c) { return c >= 'a' && c <= 'z'; }
static Bytes fold(span<const Byte> in) {
  Bytes out;
  out.reserve(in.size() + in.size() / 8);
  for (size_t i = 0; i < in.size();) {
    auto c = in[i++];
    if (c == 1 || c == 2)
      return {};
    if (!upper(c)) {
      out.push_back(c);
      continue;
    }
    size_t end = i;
    while (end < in.size() && upper(in[end]))
      ++end;
    if (end > i && (end == in.size() || !lower(in[end]))) {
      out.push_back(2);
      out.push_back(c + 32);
      while (i < end)
        out.push_back(in[i++] + 32);
    } else {
      do {
        out.push_back(1);
        out.push_back(in[i - 1] + 32);
      } while (i++ < end);
      i = end;
    }
  }
  return out;
}
// Markers disappear, so the write cursor never overtakes the read cursor.
static void unfold(Bytes &in) {
  size_t written = 0;
  int cap = 0;
  for (Byte c : in) {
    if (c == 1 || c == 2) {
      cap = c;
      continue;
    }
    if (!lower(c))
      cap = 0;
    in[written++] = cap ? c - 32 : c;
    if (cap == 1)
      cap = 0;
  }
  in.resize(written);
}
struct Range {
  U lo = 0, hi = ~0u, x = 0;
  size_t pos = 0;
  Bytes &buf;
  Byte read() {
    if (pos >= buf.size())
      throw runtime_error("truncated stream");
    return buf[pos++];
  }
  template <bool dec> int bit(int b, int p) {
    U mid = lo + ((L(hi - lo) * p) >> 16);
    if constexpr (dec)
      b = x <= mid;
    if (b)
      hi = mid;
    else
      lo = mid + 1;
    while ((lo ^ hi) < (1u << 24)) {
      if constexpr (dec)
        x = x * 256 + read();
      else
        buf.push_back(hi >> 24);
      lo <<= 8;
      hi = hi * 256 + 255;
    }
    return b;
  }
};

// A nibble tree fits into 17 bytes including the fingerprint.
struct __attribute__((packed)) Bucket {
  uint16_t tag;
  Byte s[15];
};
struct Transition {
  Byte next[2];
  int prior;
};
struct Tables {
  Transition state[256];
  int sigmoid[4097], logit[4096];
  Tables() {
    // Repeated multiplication by 1+1/256 approximates exp(x).
    L odds = 1 << 20;
    for (int i = 0; i <= 2048; i++) {
      int p = (65536ULL << 20) / ((1 << 20) + odds);
      sigmoid[2048 - i] = p;
      sigmoid[2048 + i] = 65536 - p;
      odds += (odds + 128) >> 8;
    }
    for (int i = 0; i < 4096; i++)
      logit[i] =
          int(lower_bound(sigmoid, sigmoid + 4096, i * 16 + 8) - sigmoid) -
          2048;
    for (int i = 0; i < 256; i++) {
      int a = i >> 4, b = i & 15;
      state[i].prior = (2 * b + 1) * 65536 / (2 * (a + b + 1));
      auto decay = [](int n) { return n < 9 ? n : (9 / 2) + n / 3; };
      state[i].next[0] = min(15, a + 1) * 16 + decay(b);
      state[i].next[1] = decay(a) * 16 + min(15, b + 1);
    }
  }
} t;
static U hash32(U h) {
  h ^= h >> 16;
  h *= 0x7feb352d;
  h ^= h >> 15;
  return h;
}
#include "raster.h"
static void put(Bytes &b, U x) {
  for (int i = 0; i < 4; i++) {
    b.push_back(x & 255);
    x >>= 8;
  }
}
static U get(const Bytes &b, int offset) {
  U x = 0;
  for (int i = 3; i >= 0; i--)
    x = x * 256 + b.at(offset + i);
  return x;
}
static U check(const Bytes &b) { return crc32(0, b.data(), b.size()); }
static Bytes encodeRaster(Bytes &in, U width) {
  Bytes out = {'P', 'N', 1, 2};
  put(out, in.size());
  put(out, check(in));
  put(out, width);
  Range rc{0, ~0u, 0, 0, out};
  raster<false>(in, width, rc);
  for (int j = 3; j >= 0; j--)
    out.push_back(rc.lo >> (8 * j));
  return out;
}
static Bytes decodeRaster(Bytes &in, U n) {
  Bytes out(n);
  Range rc{0, ~0u, 0, 16, in};
  for (int k = 0; k < 4; k++)
    rc.x = rc.x * 256 + rc.read();
  raster<true>(out, get(in, 12), rc);
  if (rc.pos != in.size() || check(out) != get(in, 8))
    throw runtime_error("invalid image");
  return out;
}
