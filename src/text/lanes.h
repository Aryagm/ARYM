#include <cstring>
#include <memory>
extern "C" {
void *newPredictor(const void *);
void encodePart(CPpmd8 *, void *, const Byte *, size_t);
int decodePart(CPpmd8 *, void *, Byte *, size_t);
}
#ifdef PPMD_32BIT
#error Shared prediction requires offset-based PPMd
#endif

// Snapshot only after a complete symbol. All references inside the arena
// are offsets. Rebase the external cursors into a private arena per lane.
struct Context : PPM {
  unique_ptr<void, decltype(&free)> state;
  Context(U mem, const Context *seed)
      : PPM(mem, 6),
        state(newPredictor(seed ? seed->state.get() : nullptr), free) {
    if (!state)
      throw bad_alloc();
    if (!seed)
      return;
    auto &old = seed->model;
    Byte *base = model.Base;
    // The gap between the growing low and high allocation fronts is unused.
    memcpy(base, old.Base, old.LoUnit - old.Base);
    memcpy(base + (old.HiUnit - old.Base), old.HiUnit,
           old.Base + old.Size + old.AlignOffset - old.HiUnit);
    model = old;
    model.Base = base;
    auto local = [&](auto p) {
      return reinterpret_cast<decltype(p)>(
          base + (reinterpret_cast<Byte *>(p) - old.Base));
    };
    model.MinContext = local(old.MinContext);
    model.MaxContext = local(old.MaxContext);
    model.FoundState = local(old.FoundState);
    model.LoUnit = local(old.LoUnit);
    model.HiUnit = local(old.HiUnit);
    model.Text = local(old.Text);
    model.UnitsStart = local(old.UnitsStart);
  }
};
static unsigned lanes = 1, warm = 0;
static void part(Context &ctx, Byte *raw, size_t n, Bytes &coded, bool dec) {
  auto *p = &ctx.model;
  if (dec) {
    Source src(coded);
    src.pos = 0;
    p->Stream.In = &src;
    if (!Ppmd8_RangeDec_Init(p) || !decodePart(p, ctx.state.get(), raw, n) ||
        src.exhausted || src.pos != coded.size())
      throw runtime_error("invalid lane");
  } else {
    Sink sink(coded);
    p->Stream.Out = &sink;
    Ppmd8_RangeEnc_Init(p);
    encodePart(p, ctx.state.get(), raw, n);
    Ppmd8_RangeEnc_FlushData(p);
  }
  p->Stream.Out = nullptr;
}
static void parallelPPM(Bytes &raw, Bytes &archive, size_t start, bool dec) {
  U k = lanes, prefix = min<size_t>(warm, raw.size() / 3);
  if (dec) {
    k = archive.at(start++);
    prefix = get(archive, start);
    start += 4;
    if (k < 2 || k > 8 || prefix > raw.size() / 3 || raw.size() < k)
      throw runtime_error("bad partition");
  } else {
    archive.push_back(k);
    put(archive, prefix);
  }
  vector<Bytes> chunks(k + 1);
  if (dec) {
    for (U i = prefix ? 0 : 1; i <= k; i++) {
      U len = get(archive, start);
      start += 4;
      if (len < 4 || start + len > archive.size())
        throw runtime_error("bad lane length");
      chunks[i].assign(archive.begin() + start, archive.begin() + start + len);
      start += len;
    }
    if (start != archive.size())
      throw runtime_error("trailing bytes");
  }
  U mem = (72 / k) << 20;
  // Sample the beginning of each contiguous region for a more diverse seed.
  auto reorder = [&](bool undo) {
    Bytes tmp(raw.size());
    for (U i = 0; i < k; i++) {
      size_t a = prefix * i / k, b = prefix * (i + 1) / k;
      size_t x = (raw.size() - prefix) * i / k,
             y = (raw.size() - prefix) * (i + 1) / k;
      auto moveRange = [&](size_t at, size_t dest, size_t len) {
        if (undo)
          swap(at, dest);
        memcpy(tmp.data() + dest, raw.data() + at, len);
      };
      moveRange(a + x, a, b - a);
      moveRange(b + x, prefix + x, y - x);
    }
    raw.swap(tmp);
  };
  if (!dec && prefix)
    reorder(false);
  unique_ptr<Context> common;
  if (prefix) {
    common = make_unique<Context>(mem, nullptr);
    part(*common, raw.data(), prefix, chunks[0], dec);
  }
  // Once the copies exist, the original model can process lane zero.
  vector<unique_ptr<Context>> states(k);
  for (U i = 1; i < k; i++)
    states[i] = make_unique<Context>(mem, common.get());
  states[0] = common ? std::move(common) : make_unique<Context>(mem, nullptr);
  auto work = [&](U i) {
    size_t a = prefix + (raw.size() - prefix) * i / k,
           b = prefix + (raw.size() - prefix) * (i + 1) / k;
    part(*states[i], raw.data() + a, b - a, chunks[i + 1], dec);
  };
  vector<future<void>> jobs;
  for (U i = 1; i < k; i++)
    jobs.push_back(async(launch::async, work, i));
  work(0);
  for (auto &job : jobs)
    job.get();
  if (dec && prefix)
    reorder(true);
  if (!dec)
    for (auto &c : chunks)
      if (!c.empty()) {
        put(archive, c.size());
        archive.insert(archive.end(), c.begin(), c.end());
      }
}
