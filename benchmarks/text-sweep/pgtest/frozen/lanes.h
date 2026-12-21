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
  Context(U mem, const Context *seed, bool cutoff)
      : PPM(mem, 6, cutoff),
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
static void part(Context &ctx, Byte *raw, size_t n, Bytes &coded, bool dec,
                 span<const Byte> view) {
  auto *p = &ctx.model;
  if (dec) {
    Source src(view);
    src.pos = 0;
    p->Stream.In = &src;
    if (!Ppmd8_RangeDec_Init(p) || !decodePart(p, ctx.state.get(), raw, n) ||
        src.exhausted || src.pos != view.size())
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
static void parallelPPM(Bytes &raw, Bytes &archive, size_t start, bool dec,
                        U k = 1, U seed = 0) {
  U prefix = min<size_t>(seed, raw.size() / 3);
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
  vector<span<const Byte>> views(k + 1);
  if (dec) {
    for (U i = prefix ? 0 : 1; i <= k; i++) {
      U len = get(archive, start);
      start += 4;
      if (len < 4 || start + len > archive.size())
        throw runtime_error("bad lane length");
      views[i] = span<const Byte>(archive).subspan(start, len);
      start += len;
    }
    if (start != archive.size())
      throw runtime_error("trailing bytes");
  }
  // PT uses a bounded model per lane. The decoder derives the same
  // allocation from the archive alone, independent of local core count.
  U mem = (72 / k) << 20;
  bool cutoff = archive[1] == 'U';
  if (archive[1] == 'T' || cutoff) {
    if (k > 4 || prefix > 131072)
      throw runtime_error("bad adaptive partition");
    mem = clamp<U>(raw.size() / k / (1u << 17), 8, 26) << 20;
  }
  // Gather just the warmup bytes. The rest of each region stays in place,
  // so both encoding and decoding can work directly in the raw buffer.
  Bytes sample(prefix);
  auto split = [&](size_t i) { return (raw.size() - prefix) * i / k; };
  auto head = [&](size_t i) { return size_t(prefix) * i / k; };
  auto scatter = [&](bool undo) {
    for (U i = 0; i < k; ++i) {
      auto len = head(i + 1) - head(i);
      Byte *from = raw.data() + split(i) + head(i);
      Byte *to = sample.data() + head(i);
      if (undo)
        swap(from, to);
      memcpy(to, from, len);
    }
  };
  if (!dec && prefix)
    scatter(false);
  unique_ptr<Context> common;
  if (prefix) {
    common = make_unique<Context>(mem, nullptr, cutoff);
    part(*common, sample.data(), prefix, chunks[0], dec, views[0]);
    if (dec)
      scatter(true);
  }
  // Once the copies exist, the original model can process lane zero.
  vector<unique_ptr<Context>> states(k);
  for (U i = 1; i < k; i++)
    states[i] = make_unique<Context>(mem, common.get(), cutoff);
  states[0] =
      common ? std::move(common) : make_unique<Context>(mem, nullptr, cutoff);
  auto work = [&](U i) {
    auto state = std::move(states[i]);
    part(*state, raw.data() + split(i) + head(i + 1), split(i + 1) - split(i),
         chunks[i + 1], dec, views[i + 1]);
  };
  vector<future<void>> jobs;
  for (U i = 1; i < k; i++)
    jobs.push_back(async(launch::async, work, i));
  work(0);
  for (auto &job : jobs)
    job.get();

  if (!dec)
    for (auto &c : chunks)
      if (!c.empty()) {
        put(archive, c.size());
        archive.insert(archive.end(), c.begin(), c.end());
      }
}
