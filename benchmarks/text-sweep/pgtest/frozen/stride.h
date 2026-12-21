#pragma once
// Fixed-width record transpose. Finds a byte period W at which the data
// repeats far more often than at neighbouring lags, locates the longest run
// of windows that keep that period, and stores that run column-major (byte j
// of every record together) before the inner coder. Generic: no format rules.
// Layout: 'F','X',1,0 | size | crc | W | start | rows | inner payload.
// Include after lanes.h so inner/unpackInner are in scope (declared below).
Bytes inner(Bytes &input, unsigned blocks);
Bytes unpackInner(Bytes &input);

namespace fixed {
static constexpr U kMaxWidth = 2048, kWindow = 4096;

// Fraction*1024 of sampled positions i in [lo,hi) with b[i]==b[i-d].
static U matchRate(const Bytes &b, size_t lo, size_t hi, U d, U samples) {
  if (hi <= lo + d)
    return 0;
  size_t first = lo + d, span = hi - first;
  U n = min<size_t>(samples, span), hit = 0;
  for (U k = 0; k < n; k++) {
    size_t i = first + k * span / n;
    hit += b[i] == b[i - d];
  }
  return n ? hit * 1024ull / n : 0;
}

// Best period over the whole input; 0 when nothing stands out.
static U detect(const Bytes &b) {
  U maxW = min<size_t>(kMaxWidth, b.size() / 32);
  if (maxW < 2)
    return 0;
  Buffer<U> score(maxW + 1);
  for (U d = 1; d <= maxW; d++)
    score[d] = matchRate(b, 0, b.size(), d, 1024);
  Buffer<U> sorted(score.begin() + 1, score.end());
  nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
  U median = sorted[sorted.size() / 2];
  U best = 0, width = 0;
  for (U d = 2; d <= maxW; d++)
    if (score[d] > best)
      best = score[d], width = d;
  if (!width || best < median + 160 || best * 4 < median * 5)
    return 0;
  // Multiples of the true period score about as well; keep the smallest.
  for (U d = 2; d < width; d++)
    if (width % d == 0 && score[d] * 10 >= best * 9)
      return d;
  return width;
}

// Longest run of windows whose lag-W agreement beats nearby lags.
static pair<size_t, size_t> region(const Bytes &b, U w) {
  size_t win = max<size_t>(kWindow, size_t(w) * 8), runStart = 0, bestLo = 0,
         bestHi = 0;
  bool open = false;
  for (size_t lo = 0; lo < b.size(); lo += win) {
    size_t hi = min(b.size(), lo + win);
    U at = matchRate(b, lo, hi, w, 1024);
    U off = max(matchRate(b, lo, hi, w + 1, 1024),
                matchRate(b, lo, hi, max<U>(1, w - 1), 1024));
    bool good = hi - lo >= w * 2 && at >= off + 100;
    if (good && !open)
      runStart = lo, open = true;
    if ((!good || hi == b.size()) && open) {
      size_t end = good ? hi : lo;
      if (end - runStart > bestHi - bestLo)
        bestLo = runStart, bestHi = end;
      open = false;
    }
  }
  return {bestLo, bestHi};
}

static void transpose(const Byte *src, Byte *dst, size_t rows, U w) {
  for (size_t r = 0; r < rows; r++)
    for (U c = 0; c < w; c++)
      dst[c * rows + r] = src[r * w + c];
}
static void untranspose(const Byte *src, Byte *dst, size_t rows, U w) {
  for (U c = 0; c < w; c++)
    for (size_t r = 0; r < rows; r++)
      dst[r * w + c] = src[c * rows + r];
}

// Encoder-only analysis: width, start offset, row count. rows==0 means skip.
struct Plan {
  U width = 0, start = 0, rows = 0;
};
static Plan plan(const Bytes &src) {
  Plan p;
  if (src.size() < 16384 || src.size() > (1u << 28))
    return p;
  // Avoid the lag scan on prose. Sample across the file so text headers
  // do not hide binary records.
  unsigned controls = 0;
  for (size_t i = 0; i < 2048; i++) {
    auto c = src[i * src.size() / 2048];
    controls += c < 9 || (c > 13 && c < 32);
  }
  if (controls < 32)
    return p;
  U w = detect(src);
  if (!w)
    return p;
  auto [lo, hi] = region(src, w);
  size_t rows = (hi - lo) / w;
  if (rows < 64 || rows * w < 8192)
    return p;
  p.width = w, p.start = lo, p.rows = rows;
  return p;
}

static Bytes reorder(const Bytes &src, const Plan &p) {
  Bytes out(src);
  transpose(src.data() + p.start, out.data() + p.start, p.rows, p.width);
  return out;
}

// Returns empty when the transpose is not worth it; otherwise a full archive.
static Bytes pack(const Bytes &src) {
  Plan p = plan(src);
  if (!p.rows)
    return {};
  Bytes moved = reorder(src, p), plain(src);
  Bytes coded = inner(moved, 1);
  Bytes base = inner(plain, 1);
  // Require a clear gain so the header and the trial never cost bytes.
  if (coded.size() + 24 + coded.size() / 100 >= base.size())
    return {};
  Bytes out = {'F', 'X', 1, 0};
  put(out, src.size());
  put(out, check(src));
  put(out, p.width);
  put(out, p.start);
  put(out, p.rows);
  out.insert(out.end(), coded.begin(), coded.end());
  return out;
}

static Bytes unpack(const Bytes &archive) {
  if (archive.size() < 24 || archive[0] != 'F' || archive[1] != 'X' ||
      archive[2] != 1 || archive[3] != 0)
    throw runtime_error("bad stride header");
  U n = get(archive, 4), crc = get(archive, 8), w = get(archive, 12),
    start = get(archive, 16), rows = get(archive, 20);
  if (n > (1u << 28) || w < 2 || w > kMaxWidth || !rows ||
      L(start) + L(rows) * w > n)
    throw runtime_error("bad stride geometry");
  Bytes payload(archive.begin() + 24, archive.end());
  Bytes moved = unpackInner(payload);
  if (moved.size() != n)
    throw runtime_error("bad stride size");
  Bytes out(moved);
  untranspose(moved.data() + start, out.data() + start, rows, w);
  if (check(out) != crc)
    throw runtime_error("bad stride crc");
  return out;
}
} // namespace fixed
