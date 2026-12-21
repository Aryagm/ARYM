#include "decimal.h"
#include "parallel.h"
#include "flow.h"
#include "lex.h"
#include "memory.h"
#include "small.h"
#include "records.h"
#include "wrap.h"
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <future>
#include <thread>
#include <span>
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
  PPM(U n, unsigned order, bool cutoff = false) {
    Ppmd8_Construct(&model);
    if (!Ppmd8_Alloc(&model, n, &allocator))
      throw bad_alloc();
    Ppmd8_Init(&model, order,
               cutoff ? PPMD8_RESTORE_METHOD_CUT_OFF
                      : PPMD8_RESTORE_METHOD_RESTART);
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
  span<const Byte> data;
  mutable size_t pos = 12;
  mutable bool exhausted = false;
  Source(span<const Byte> b) : data(b) {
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
#include "bwt.h"
#include "stride.h"
static unsigned orderFor(U n) { return n >= 700000 ? 6 : 8; }
#ifndef MEMBIG
#define MEMBIG (34u << 20)
#endif
#ifndef MEMSMALL
#define MEMSMALL (11u << 20)
#endif
static U memory(U n) { return n > 3000000 ? MEMBIG : MEMSMALL; }
static string mode;
static bool bscStatic = true;
static bool phase4 = false, cutoff = false, hybrid = false;
static bool usesBypass() { return mode == "phase2" || mode == "phase3"; }
// Use a bounded prefix so extending a document doesn't switch models by size.
// Dense quoted fields are a proxy for repetitive record-oriented data.
static constexpr size_t mixerLimit = 650000;
static bool preferMixer(const Bytes &input) {
  const size_t n = min<size_t>(input.size(), 32768);
  if (!n)
    return true;
  size_t quotes = 0, separators = 0, controls = 0;
  for (size_t i = 0; i < n; ++i) {
    Byte c = input[i];
    quotes += c == '"';
    separators += c == ':' || c == ',';
    controls += c < 9 || (c > 13 && c < 32);
  }
  return (quotes * 25 >= n && separators * 50 >= n) ||
         (controls * 20 >= n && input.size() <= mixerLimit);
}
// Serial seed length for phase4-fast shared lanes. The seed is coded alone
// before the lanes start, so it costs wall time in proportion to its length,
// while its benefit is teaching the clones the statistics they would
// otherwise each learn cold. Estimate how much there is to learn from the
// number of distinct order-1 contexts in a small sample (about 48 sightings
// per context), and bound the serial share to 1/16 of one lane. The result
// is stored in the archive, so the decoder needs no change. ARYM_SEED_KIB
// overrides it for controls; 0 skips the serial seed entirely.
static U seedLength(const Bytes &b, U k) {
  if (const char *e = getenv("ARYM_SEED_KIB"))
    return min<U>(strtoul(e, nullptr, 10), 128) * 1024;
  const size_t n = min<size_t>(b.size(), 65536);
  vector<bool> seen(65536);
  U distinct = 0;
  for (size_t i = 1; i < n; ++i) {
    U ctx = U(b[i - 1]) << 8 | b[i];
    distinct += !seen[ctx];
    seen[ctx] = true;
  }
  U need = distinct * 48, budget = b.size() / k / 16;
  U s = min<U>({need, budget, 131072}) & ~4095u;
  return s < 16384 ? 0 : s;
}
Bytes inner(Bytes &input, unsigned blocks) {
  if ((mode == "adaptive" || mode == "select" || mode == "records" ||
       mode == "phase1" || usesBypass())
          ? preferMixer(input)
          : input.size() <= mixerLimit)
    return encode<Compact>(input, usesBypass());
  U width = stride(input);
  if (width)
    return encodeRaster(input, width);
  bool parallel = phase4 && blocks == 1 && input.size() >= 2200000 &&
                  4u >= 4;
  U crc = check(input);
  U total = input.size();
  Bytes joined, side;
  Byte crlf = 0, wrap = 0;
  bool lay = layoutEncode(input, joined, side, crlf, wrap, parallel);
  if (lay)
    input.swap(joined);
  Bytes{}.swap(joined);
  Bytes f = parallel ? foldParallel(input) : fold(input);
  bool use = !f.empty();
  if (use)
    input.swap(f);
  Bytes{}.swap(f);
  // Local settings avoid races between concurrent outer blocks. Reuse
  // the PQ format, which stores both lane count and seed length.
  unsigned count = lanes, seed = warm;
  if (usesBypass() && total >= (mode == "phase3" ? 393216u : 524288u) &&
      4u >= 2 * blocks) {
    // Reserve a share of the available hardware for each concurrent block.
    count = mode == "phase3" ? min({4u, 4u / blocks,
                                    max(2u, total / 393216u)})
                             : 2;
    if (blocks == 4)
      count = min(count, 3u);
    seed = min<unsigned>(131072, input.size() / 8);
  }
  auto w = lexEncode(input, count > 1 && seed < 524288, phase4, parallel);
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
  if (count > 1 && input.size() >= count) {
    out[1] = cutoff ? 'U' : mode == "phase3" ? 'T' : 'Q';
    if (parallel && !cutoff && !hybrid && seed)
      seed = seedLength(input, count);
    bwt::encodeInto(input, out, bscStatic);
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
                     : (input[1] != 'R' && input[1] != 'Q' && input[1] != 'T' &&
                        input[1] != 'U')) ||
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
  // Count concurrent decodes (independent blocks, numeric parts, batch jobs)
  // so postprocessing only fans out for a large standalone 4-lane stream.
  static atomic<int> active{0};
  struct Active {
    Active() { ++active; }
    ~Active() { --active; }
  } guard;
  bool laned = input[1] == 'Q' || input[1] == 'T' || input[1] == 'U';
  bool wide = laned && n >= 2000000 && start < input.size() &&
              input[start] == 4;
  Bytes out(n);
  if (laned)
    {out = bwt::decode(input.data() + start, input.size() - start); wide = n >= 2000000;}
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
  wide = wide && active.load() == 1;
  if (input[3] & 4) {
    if (!wide || !lexDecodeParallel(out, out, input[3] & 1)) {
      out = lexDecode(out);
      if (input[3] & 1)
        unfold(out);
    }
  } else if (input[3] & 1) {
    if (wide)
      unfoldParallel(out);
    else
      unfold(out);
  }
  if (input[2] == 2)
    out = layoutDecode(out, side, crlf, width,
                       input[1]=='T' && wide && total>=2200000);
  if (input[2] == 2 && out.size() != total)
    throw runtime_error("bad size");
  if (check(out) != get(input, 8))
    throw runtime_error("bad checksum");
  return out;
}
Bytes compressFile(Bytes &input, unsigned groups = 1, unsigned blocks = 1) {
  if (mode == "phase1" || usesBypass()) {
    auto numeric = decimal::pack(input, cutoff);
    if (!numeric.empty())
      return numeric;
  }
  if (mode == "records" || mode == "phase1" || usesBypass()) {
    auto packed = packRecords(input, groups, mode != "records", usesBypass(), cutoff);
    if (!packed.empty())
      return packed;
  }
  if (phase4) {
    auto packed = fixed::pack(input);
    if (!packed.empty())
      return packed;
  }
  U crc = 0;
  auto side = wrapEncode(input, crc);
  auto b = inner(input, blocks);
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
  if (!input.empty() && input[0] == 'F')
    return fixed::unpack(input);
  if (!input.empty() && input[0] == 'N')
    return decimal::unpack(input);
  if (!input.empty() && input[0] == 'J')
    return unpackRecords(input);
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

// Prose-like input: no binary controls, mostly letters and whitespace, and
// not record-like by the mixer test. Such text gains more from one shared
// dictionary and one seeded multi-lane model than from cold outer blocks.
static bool proseLike(const Bytes &b) {
  const size_t n = min<size_t>(b.size(), 65536);
  size_t letters = 0, controls = 0;
  for (size_t i = 0; i < n; ++i) {
    Byte c = b[i];
    letters += (c | 32) - 'a' < 26u || c == ' ' || c == '\n' || c >= 128;
    controls += c < 9 || (c > 13 && c < 32) || c == 127;
  }
  return n && !controls && letters * 10 >= n * 7 && !preferMixer(b);
}
using Pair = pair<string, string>;
void one(const Pair &job, bool decode, unsigned groups = 1) {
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
  vector<Bytes> blocks;
#ifdef ARYM_BSC
  if ((decode && b.size() >= 4 && !memcmp(b.data(), "BWT\1", 4)) ||
      (!decode && hybrid && b.size() >= 4000000))
    result = bwt::code(b, decode);
  else
#endif
      if (decode) {
    result = b.size() >= 5 && !memcmp(b.data(), "RB01", 4)
                 ? independent(b, blocks, true)
                 : decompressFile(b);
  } else if (mode == "turbo" || mode == "adaptive" || mode == "select" ||
             mode == "records" || mode == "phase1" || usesBypass() ||
             mode == "sections") {
    // Shared lanes: one stream whose lanes all clone a common seeded model,
    // in place of independent outer blocks with their own cold models.
    if (phase4 && b.size() >= 2 * 1100000 && proseLike(b))
      result = compressFile(b, groups, 1);
    else
      result = independent(b, blocks, false, mode == "sections", groups);
  } else {
    if (mode == "shared") {
      lanes = clamp<size_t>(b.size() / 1200000, 1, 4);
      warm = 768 * 1024;
    }
    result = compressFile(b);
  }
  ofstream out(dst, ios::binary);
  if (!result.empty())
    out.write(reinterpret_cast<const char *>(result.data()), result.size());
  for (const auto &block : blocks)
    if (!block.empty())
      out.write(reinterpret_cast<const char *>(block.data()), block.size());
  out.close();
  if (!out)
    throw runtime_error("write failed");
}
int main(int argc, char **argv) try {
  if (argc < 4)
    throw runtime_error("usage: arym "
                        "c|dense|shared|turbo|adaptive|select|records|phase1|"
                        "phase2|phase3|phase4|phase4-fast|phase4-bwt|"
                        "sections|d input output "
                        "[lanes seed_KiB | records_groups]");
  mode = argv[1];
  if (mode == "phase4") { bscStatic = false; mode = "phase4-fast"; }
  hybrid = mode == "phase4-bwt";
#ifndef ARYM_BSC
  if (hybrid)
    throw runtime_error("phase4-bwt requires libbsc");
#endif
  cutoff = mode == "phase4";
  phase4 = cutoff || hybrid || mode == "phase4-fast";
  if (phase4)
    mode = "phase3";
  bool decode = mode == "d";
  if (!decode && mode != "dense" && mode != "shared" && mode != "turbo" &&
      mode != "sections" && mode != "adaptive" && mode != "select" &&
      mode != "records" && mode != "phase1" && mode != "phase2" &&
      mode != "phase3" && mode != "c")
    throw runtime_error("unknown mode");
  bool batch = string(argv[2]) == "--batch";
  if (batch && mode != "c" && mode != "dense" && !decode)
    throw runtime_error("use dense for batch encoding");
  unsigned groups = mode == "phase1" || usesBypass() ? 4 : 1;
  if (argc == 5 && mode == "records") {
    string n = argv[4];
    if (n.size() != 1 || n[0] < '1' || n[0] > '4')
      throw runtime_error("records expects 1 to 4 groups");
    groups = n[0] - '0';
  } else if (argc == 6 && mode == "c" && !batch) {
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
    one({argv[2], argv[3]}, decode, groups);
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
      n = ch == 'S' ? 0 : mixerLimit + 1;
    }
    (n > mixerLimit ? large : small).push_back(job);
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
