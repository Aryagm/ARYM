#pragma once
#include "common.h"
#include <charconv>
#include <future>

// Defined in codec.cpp; neither calls back into decimal::pack.
Bytes inner(Bytes &input, unsigned blocks);
Bytes unpackInner(Bytes &input);

// Keep the printed precision and sign (including negative zero). Predict
// millionths as integers and store the exact remaining decimal digits.
namespace decimal {
constexpr int64_t unit = 1000000000, scale = 1000000000000000;
static bool digit(Byte c) { return c >= '0' && c <= '9'; }
static void emit(Bytes &dst, int64_t x) {
  uint64_t v = x < 0 ? -2 * x - 1 : 2 * x;
  while (v >= 128) {
    dst.push_back(Byte(v | 128));
    v >>= 7;
  }
  dst.push_back(Byte(v));
}
static int64_t read(const Bytes &buf, size_t &p, size_t end) {
  uint64_t v = 0;
  for (unsigned shift = 0; shift <= 28 && p < end; shift += 7) {
    Byte b = buf[p++];
    v |= uint64_t(b & 127) << shift;
    if (b < 128)
      return v & 1 ? -int64_t(v / 2) - 1 : int64_t(v / 2);
  }
  throw runtime_error("bad decimal integer");
}
static Bytes pack(const Bytes &src, bool advanced = false) {
  size_t n = min<size_t>(src.size(), 32768);
  if (n < 4096 || count(src.begin(), src.begin() + n, '.') < n / 64)
    return {};
  // Formatting whitespace varies across otherwise equivalent numeric arrays.
  size_t visible =
      count_if(src.begin(), src.begin() + n, [](Byte c) { return c > 32; });
  if (count_if(src.begin(), src.begin() + n, digit) < visible * 2 / 3 ||
      find(src.begin(), src.end(), 0) != src.end())
    return {};
  Bytes pattern, precision, tail, delta;
  Buffer<int64_t> values;
  int64_t last[2] = {};
  uint64_t costs[2] = {};
  for (size_t i = 0; i < src.size();) {
    bool neg = src[i] == '-';
    size_t p = i + neg, start = p;
    if (p >= src.size() || !digit(src[p]) || (i && digit(src[i - 1]))) {
      pattern.push_back(src[i++]);
      continue;
    }
    int64_t x = 0;
    while (p < src.size() && digit(src[p]) && p - start < 3)
      x = x * 10 + src[p++] - '0';
    if (p >= src.size() || src[p] != '.' ||
        (p - start > 1 && src[start] == '0')) {
      pattern.push_back(src[i++]);
      continue;
    }
    size_t frac = ++p;
    while (p < src.size() && digit(src[p]) && p - frac < 15)
      x = x * 10 + src[p++] - '0';
    if (p == frac || (p < src.size() && digit(src[p]))) {
      pattern.push_back(src[i++]);
      continue;
    }
    precision.push_back(Byte(p - frac + 16 * neg));
    for (size_t j = p - frac; j < 15; ++j)
      x *= 10;
    int64_t whole = (x + unit / 2) / unit;
    emit(tail, x - whole * unit);
    if (neg)
      whole = -whole;
    for (int j = 0; j < 2; ++j)
      costs[j] += abs(whole - last[j]);
    last[1] = last[0];
    last[0] = whole;
    values.push_back(whole);
    pattern.push_back(0);
    i = p;
  }
  if (values.size() < src.size() / 40 || tail.size() > values.size() * 2)
    return {};
  unsigned lag = costs[1] < costs[0] ? 2 : 1;
  for (size_t i = 0; i < values.size(); ++i)
    emit(delta, values[i] - (i >= lag ? values[i - lag] : 0));
  if (advanced) {
    // ND version lag+2: each stream is coded separately by the inner
    // context-mixing/PPM coder (method 1) or stored raw (method 0).
    Bytes out = {'N', 'D', Byte(lag + 2)};
    put(out, src.size());
    put(out, check(src));
    Bytes *parts[4] = {&pattern, &precision, &tail, &delta};
    future<Bytes> jobs[4];
    for (int i = 0; i < 4; ++i)
      jobs[i] = async(launch::async, [part = parts[i]] {
        if (part->size() < 64)
          return Bytes{};
        Bytes copy = *part;
        return inner(copy, 4);
      });
    for (int i = 0; i < 4; ++i) {
      Bytes *part = parts[i], coded = jobs[i].get();
      bool use = !coded.empty() && coded.size() < part->size();
      Bytes &body = use ? coded : *part;
      out.push_back(Byte(use));
      put(out, part->size());
      put(out, body.size());
      out.insert(out.end(), body.begin(), body.end());
    }
    if (out.size() >= src.size())
      return {};
    return out;
  }
  Bytes data;
  put(data, pattern.size());
  put(data, precision.size());
  put(data, tail.size());
  for (auto part : {&pattern, &precision, &tail, &delta})
    data.insert(data.end(), part->begin(), part->end());
  if (data.size() >= src.size())
    return {};
  Bytes out = {'N', 'D', Byte(lag)};
  put(out, src.size());
  put(out, check(src));
  put(out, data.size());
  uLongf bound = compressBound(data.size());
  out.resize(15 + bound);
  if (compress2(out.data() + 15, &bound, data.data(), data.size(), 3) != Z_OK)
    throw runtime_error("decimal deflate");
  out.resize(15 + bound);
  return out;
}
static Bytes unpack(const Bytes &src) {
  if (src.size() < 11 || src[1] != 'D' || src[2] < 1 || src[2] > 4 ||
      get(src, 3) > (1u << 27))
    throw runtime_error("bad decimal header");
  bool advanced = src[2] > 2;
  unsigned lag = src[2] - 2 * advanced;
  size_t limit = get(src, 3);
  Bytes data;
  if (advanced) {
    // Rebuild the legacy layout: three stream lengths then four streams.
    Bytes parts[4];
    bool coded[4];
    size_t pos = 11, sum = 0, raws[4];
    for (int i = 0; i < 4; ++i) {
      auto &part = parts[i];
      if (pos + 9 > src.size() || src[pos] > 1)
        throw runtime_error("bad decimal stream header");
      coded[i] = src[pos];
      size_t raw = raws[i] = get(src, pos + 1), len = get(src, pos + 5);
      pos += 9;
      if (len > src.size() - pos || raw > 2 * limit + 64 ||
          (!coded[i] && len != raw))
        throw runtime_error("bad decimal stream length");
      part.assign(src.begin() + pos, src.begin() + pos + len);
      pos += len;
      sum += raw;
      if (sum > 4 * limit + 64)
        throw runtime_error("bad decimal stream total");
    }
    if (pos != src.size())
      throw runtime_error("bad decimal trailing data");
    future<void> jobs[4];
    for (int i = 0; i < 4; ++i)
      if (coded[i])
        jobs[i] = async(launch::async,
                        [&part = parts[i]] { part = unpackInner(part); });
    for (int i = 0; i < 4; ++i)
      if (coded[i]) {
        jobs[i].get();
        if (parts[i].size() != raws[i])
          throw runtime_error("bad decimal stream size");
      }
    for (int i = 0; i < 3; ++i)
      put(data, parts[i].size());
    for (auto &part : parts)
      data.insert(data.end(), part.begin(), part.end());
  } else {
    if (src.size() < 16 || get(src, 11) >= get(src, 3) || get(src, 11) < 12)
      throw runtime_error("bad decimal header");
    uLongf len = get(src, 11);
    uLong used = src.size() - 15;
    data.resize(len);
    if (uncompress2(data.data(), &len, src.data() + 15, &used) != Z_OK ||
        len != data.size() || used != src.size() - 15)
      throw runtime_error("bad decimal stream");
  }
  size_t len = data.size();
  size_t end = 12ull + get(data, 0), p = end, t = p + get(data, 4),
         d = t + get(data, 8), tailEnd = d, precEnd = t;
  if (d > len)
    throw runtime_error("bad decimal lengths");
  int64_t last[2] = {};
  Bytes out;
  out.reserve(limit);
  for (size_t i = 12; i < end; ++i) {
    if (out.size() >= limit)
      throw runtime_error("decimal overflow");
    if (data[i]) {
      out.push_back(data[i]);
      continue;
    }
    if (p >= precEnd)
      throw runtime_error("missing precision");
    Byte tag = data[p++];
    unsigned digits = tag & 15;
    bool neg = tag & 16;
    int64_t whole = last[lag - 1] + read(data, d, len);
    if (!digits || tag >= 32 || abs(whole) > 1000000000 ||
        (neg ? whole > 0 : whole < 0))
      throw runtime_error("bad decimal");
    last[1] = last[0];
    last[0] = whole;
    int64_t x = abs(whole) * unit + read(data, t, tailEnd);
    if (x < 0 || x >= 1000 * scale)
      throw runtime_error("decimal out of range");
    if (neg)
      out.push_back('-');
    char buf[24];
    auto e = to_chars(buf, buf + 24, x / scale).ptr;
    out.insert(out.end(), buf, e);
    out.push_back('.');
    to_chars(buf, buf + 24, scale + x % scale);
    out.insert(out.end(), buf + 1, buf + 1 + digits);
  }
  if (p != precEnd || t != tailEnd || d != len || out.size() != limit ||
      check(out) != get(src, 7))
    throw runtime_error("bad decimal checksum");
  return out;
}
} // namespace decimal
