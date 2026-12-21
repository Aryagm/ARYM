#include "flow.h"
#include "lex.h"
#include "memory.h"
#include "small.h"
#include "wrap.h"
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <future>
#include <thread>
extern "C" {
#define _Bool bool
#include "Ppmd8.h"
#undef _Bool
void encodeBuffer(CPpmd8 *, const Byte *, size_t);
int decodeBuffer(CPpmd8 *, Byte *, size_t);
}
struct PPM {
  IAlloc allocator{malloc, free};
  CPpmd8 model{};
  PPM(U n, unsigned order) {
    Ppmd8_Construct(&model);
    if (!Ppmd8_Alloc(&model, n, &allocator))
      throw bad_alloc();
    Ppmd8_Init(&model, order, PPMD8_RESTORE_METHOD_RESTART);
  }
  ~PPM() { Ppmd8_Free(&model, &allocator); }
};
struct Sink : IByteOut {
  Bytes &data;
  Sink(Bytes &b) : data(b) {
    Write = [](const IByteOut *s, Byte c) {
      static_cast<const Sink *>(s)->data.push_back(c);
    };
  }
};
struct Source : IByteIn {
  const Bytes &data;
  mutable size_t pos = 12;
  mutable bool exhausted = false;
  Source(const Bytes &b) : data(b) {
    Read = [](const IByteIn *s) -> Byte {
      auto &src = *static_cast<const Source *>(s);
      if (src.pos < src.data.size())
        return src.data[src.pos++];
      src.exhausted = true;
      return 0;
    };
  }
};
#include "lanes.h"
static unsigned orderFor(U n) { return n >= 700000 ? 6 : 8; }
#ifndef MEMBIG
#define MEMBIG (34u << 20)
#endif
#ifndef MEMSMALL
#define MEMSMALL (11u << 20)
#endif
static U memory(U n) { return n > 3000000 ? MEMBIG : MEMSMALL; }
Bytes inner(Bytes &input) {
  if (input.size() <= 650000)
    return encode<Compact>(input);
  U width = stride(input);
  if (width)
    return encodeRaster(input, width);
  U crc = check(input);
  U total = input.size();
  Bytes joined, side;
  Byte crlf = 0, wrap = 0;
  bool lay = layoutEncode(input, joined, side, crlf, wrap);
  if (lay)
    input.swap(joined);
  Bytes{}.swap(joined);
  Bytes f = fold(input);
  bool use = !f.empty();
  if (use)
    input.swap(f);
  Bytes{}.swap(f);
  auto w = lexEncode(input, lanes > 1 && warm < 524288);
  bool lex = !w.empty();
  if (lex)
    input.swap(w);
  Bytes{}.swap(w);
  Bytes out = {'P', 'R', Byte(lay ? 2 : 1), Byte(use + 4 * lex)};
  out.reserve(input.size() / 2);
  put(out, input.size());
  put(out, crc);
  if (lay) {
    put(out, total);
    out.push_back(crlf);
    out.push_back(wrap);
    put(out, side.size());
    out.insert(out.end(), side.begin(), side.end());
  }
  if (lanes > 1 && input.size() >= lanes) {
    out[1] = 'Q';
    parallelPPM(input, out, 0, false);
    return out;
  }
  PPM ppm(memory(input.size()), orderFor(input.size()));
  Sink sink(out);
  ppm.model.Stream.Out = &sink;
  Ppmd8_RangeEnc_Init(&ppm.model);
  encodeBuffer(&ppm.model, input.data(), input.size());
  Ppmd8_RangeEnc_FlushData(&ppm.model);
  return out;
}
Bytes unpackInner(Bytes &input) {
  if (input.size() >= 16 && input[0] == 'S' &&
      (input[3] == 2 || input[3] == 3 || input[3] == 6))
    return decode<Compact>(input);
  if (input.size() < 16 || input[0] != 'P' ||
      (input[3] == 2 ? input[1] != 'N'
                     : (input[1] != 'R' && input[1] != 'Q')) ||
      (input[2] != 1 && input[2] != 2) || input[3] > 5 || input[3] == 3)
    throw runtime_error("bad header");
  U n = get(input, 4);
  if (n > 1u << 28)
    throw runtime_error("oversize");
  if (input[3] == 2)
    return decodeRaster(input, n);
  size_t start = 12, total = n;
  Bytes side;
  Byte crlf = 0, width = 0;
  if (input[2] == 2) {
    total = get(input, 12);
    if (total > 1u << 28)
      throw runtime_error("oversize");
    crlf = input.at(16);
    width = input.at(17);
    U sl = get(input, 18);
    if (22 + size_t(sl) > input.size())
      throw runtime_error("bad side");
    side.assign(input.begin() + 22, input.begin() + 22 + sl);
    start = 22 + sl;
  }
  Bytes out(n);
  if (input[1] == 'Q')
    parallelPPM(out, input, start, true);
  else {
    PPM ppm(memory(n), orderFor(n));
    Source src(input);
    src.pos = start;
    ppm.model.Stream.In = &src;
    if (!Ppmd8_RangeDec_Init(&ppm.model))
      throw runtime_error("bad stream");
    if (!decodeBuffer(&ppm.model, out.data(), out.size()) || src.exhausted ||
        src.pos != input.size())
      throw runtime_error("bad end");
  }
  if (input[3] & 4)
    out = lexDecode(out);
  if (input[3] & 1)
    out = unfold(out);
  if (input[2] == 2)
    out = layoutDecode(out, side, crlf, width);
  if (input[2] == 2 && out.size() != total)
    throw runtime_error("bad size");
  if (check(out) != get(input, 8))
    throw runtime_error("bad checksum");
  return out;
}
Bytes compressFile(Bytes &input) {
  auto crc = check(input);
  auto side = wrapEncode(input);
  auto b = inner(input);
  if (side.empty())
    return b;
  Bytes out = {'W', Byte(b[0])};
  put(out, crc);
  put(out, side.size());
  out.insert(out.end(), side.begin(), side.end());
  out.insert(out.end(), b.begin(), b.end());
  return out;
}
Bytes decompressFile(Bytes &input) {
  if (input.empty() || input[0] != 'W')
    return unpackInner(input);
  size_t n = get(input, 6);
  if (n < 5 || n + 26 > input.size())
    throw runtime_error("bad wrapper");
  Bytes side(input.begin() + 10, input.begin() + 10 + n),
      b(input.begin() + 10 + n, input.end());
  auto data = unpackInner(b);
  wrapDecode(data, side);
  if (check(data) != get(input, 2))
    throw runtime_error("bad wrap crc");
  return data;
}
#include "independent.h"
static string mode;
using Pair = pair<string, string>;
void one(const Pair &job, bool decode) {
  auto &[src, dst] = job;
  ifstream in(src, ios::binary | ios::ate);
  auto n = in.tellg();
  if (n < 0 || n > (decode ? (1 << 29) : (1 << 27)) || src == dst)
    throw runtime_error("bad paths or size");
  in.seekg(0);
  Bytes b(n);
  if (!in.read((char *)b.data(), n))
    throw runtime_error("read failed");
  Bytes result;
  if (decode) {
    result = b.size() >= 5 && !memcmp(b.data(), "RB01", 4)
                 ? independent(b, true)
                 : decompressFile(b);
  } else if (mode == "turbo" || mode == "sections") {
    result = independent(b, false, mode == "sections");
  } else {
    if (mode == "shared") {
      lanes = clamp<size_t>(b.size() / 1200000, 1, 4);
      warm = 768 * 1024;
    }
    result = compressFile(b);
  }
  ofstream out(dst, ios::binary);
  out.write((char *)result.data(), result.size());
  out.close();
  if (!out)
    throw runtime_error("write failed");
}
int main(int argc, char **argv) try {
  if (argc < 4)
    throw runtime_error(
        "usage: arym c|dense|shared|turbo|sections|d input output "
        "[lanes seed_KiB]");
  mode = argv[1];
  bool decode = mode == "d";
  if (!decode && mode != "dense" && mode != "shared" && mode != "turbo" &&
      mode != "sections" && mode != "c")
    throw runtime_error("unknown mode");
  bool batch = string(argv[2]) == "--batch";
  if (batch && mode != "c" && mode != "dense" && !decode)
    throw runtime_error("use dense for batch encoding");
  if (argc == 6 && mode == "c" && !batch) {
    auto number = [](string s, unsigned max) {
      size_t end = 0;
      auto v = stoul(s, &end);
      if (end != s.size() || v > max)
        throw runtime_error("invalid setting");
      return unsigned(v);
    };
    lanes = number(argv[4], 8);
    warm = number(argv[5], 16384) * 1024;
    if (!lanes)
      throw runtime_error("invalid count");
  } else if (argc != 4)
    throw runtime_error("invalid arguments");
  if (string(argv[2]) != "--batch") {
    one({argv[2], argv[3]}, decode);
    return 0;
  }
  ifstream list(argv[3]);
  string line;
  vector<Pair> jobs;
  while (getline(list, line)) {
    auto t = line.find('\t');
    if (t == string::npos)
      throw runtime_error("invalid list");
    jobs.emplace_back(line.substr(0, t), line.substr(t + 1));
  }
  if (jobs.empty())
    throw runtime_error("empty batch");
  // Stat once per job. Schedule in descending size to reduce tail latency.
  vector<pair<uintmax_t, size_t>> order;
  for (size_t i = 0; i < jobs.size(); ++i)
    order.emplace_back(filesystem::file_size(jobs[i].first), i);
  stable_sort(order.begin(), order.end(),
              [](auto a, auto b) { return a.first > b.first; });
  vector<Pair> large, small;
  for (auto [n, i] : order) {
    auto &job = jobs[i];
    if (decode) {
      ifstream f(job.first, ios::binary);
      int ch = f.get();
      if (ch == 'W')
        ch = f.get();
      n = ch == 'S' ? 0 : 650001;
    }
    (n > 650000 ? large : small).push_back(job);
  }
  atomic<size_t> next{0};
  auto worker = [&] {
    for (;;) {
      size_t i = next++;
      if (i >= small.size())
        break;
      one(small[i], decode);
    }
  };
  auto first = async(launch::async, [&] {
    if (!large.empty())
      one(large[0], decode);
  });
  auto second = async(launch::async, [&] {
    for (size_t i = 1; i < large.size(); i++)
      one(large[i], decode);
    if (!decode)
      worker();
  });
  auto fourth = async(launch::async, worker);
  auto third = async(launch::async, worker);

  worker();
  first.get();
  second.get();
  third.get();
  fourth.get();
  return 0;
} catch (const exception &e) {
  fprintf(stderr, "%s\n", e.what());
  return 1;
}
