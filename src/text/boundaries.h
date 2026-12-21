// Chunk boundaries for splitting one large text into independently coded blocks.
// Header-only, C++17. Requires size >= blocks. One linear pass over the data.
//
//   auto cuts = boundaries::choose(data, size, 4);          // natural breaks, <=6% excess
//   auto even = boundaries::balanced(data, size, 4);        // byte quarters snapped to lines
//
// A "section start" is a line with no lowercase ASCII letter that follows at
// least `minBlank` empty lines and is followed by at least `minBlankAfter`
// (CR/LF and spaces ignored): a play or poem title in the Gutenberg
// Shakespeare, but not "ACT V" (one blank line after it). choose() takes, for each target
// k*size/n, the section start that lies within `slack` of an even block and
// keeps every block within (1+slack)*size/n; it falls back to a line start.
// Cuts are strictly increasing byte offsets in (0, size); there are blocks-1 of them.
// Measured with sprint/refine/codec on shakespeare.txt, 4 blocks: choose() gives
// 1470050 2885402 4259391 -> 1,338,559 B with RB01 framing (balanced: 1,339,678).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace boundaries {

inline size_t lineStart(const uint8_t *d, size_t pos) {
  while (pos > 0 && d[pos - 1] != '\n') --pos;
  return pos;
}

inline std::vector<size_t> sectionStarts(const uint8_t *d, size_t n, int minBlank = 4,
                                         int minBlankAfter = 2) {
  struct Line { size_t at; bool empty, caps; };
  std::vector<Line> lines;
  for (size_t i = 0; i < n;) {
    size_t e = i;
    while (e < n && d[e] != '\n') ++e;
    bool empty = true, lower = false;
    for (size_t j = i; j < e; ++j) {
      uint8_t c = d[j];
      if (c != ' ' && c != '\t' && c != '\r') empty = false;
      if (c >= 'a' && c <= 'z') lower = true;
    }
    lines.push_back({i, empty, !empty && !lower});
    i = e + 1;
  }
  std::vector<size_t> out;
  int before = 0;
  for (size_t k = 0; k < lines.size(); ++k) {
    if (lines[k].empty) { ++before; continue; }
    int after = 0;
    for (size_t j = k + 1; j < lines.size() && lines[j].empty; ++j) ++after;
    if (lines[k].caps && lines[k].at > 0 && before >= minBlank && after >= minBlankAfter)
      out.push_back(lines[k].at);
    before = 0;
  }
  return out;
}

inline std::vector<size_t> balanced(const uint8_t *d, size_t n, unsigned blocks) {
  std::vector<size_t> cuts;
  for (unsigned k = 1; k < blocks; ++k) {
    size_t c = lineStart(d, size_t(uint64_t(n) * k / blocks));
    if (c == 0 || (!cuts.empty() && c <= cuts.back())) c = size_t(uint64_t(n) * k / blocks);
    cuts.push_back(c);
  }
  return cuts;
}

// prefer: +1 picks the nearest section start at or after the target when both
// sides fit (the measured best on Shakespeare/Refine), 0 the nearest either way.
inline std::vector<size_t> choose(const uint8_t *d, size_t n, unsigned blocks,
                                  double slack = 0.06, int prefer = +1) {
  std::vector<size_t> cuts = balanced(d, n, blocks);
  if (blocks < 2) return cuts;
  const double cap = (1.0 + slack) * double(n) / blocks;
  const auto starts = sectionStarts(d, n);
  size_t prev = 0;
  for (unsigned k = 1; k < blocks; ++k) {
    const double target = double(n) * k / blocks;
    size_t best = cuts[k - 1];
    double bestScore = 1e300;
    for (size_t s : starts) {
      if (s <= prev || double(s - prev) > cap) continue;
      // the rest must still fit in the remaining blocks
      if (double(n - s) > cap * (blocks - k)) continue;
      double dist = s >= target ? s - target : target - s;
      if (dist > slack * double(n) / blocks) continue;
      double score = dist - (prefer > 0 && s >= target ? double(n) : 0);
      if (score < bestScore) bestScore = score, best = s;
    }
    if (best <= prev) best = cuts[k - 1];
    cuts[k - 1] = prev = best;
  }
  return cuts;
}

} // namespace boundaries
