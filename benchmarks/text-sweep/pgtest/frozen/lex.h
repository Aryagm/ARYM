#pragma once
// bwtspeed lex: same stream format as prefreeze lex.h, faster and leaner.
//  - count tables carry a full hash tag + length, so probes rarely memcmp;
//    the word hash is computed in the same loop that finds the word end.
//  - substitution probes a small cache-resident table of only the chosen
//    words (load <= 1/4) instead of the 65536-slot count table.
//  - encoder writes straight into the output (coded text never grows), the
//    parallel path compacts in place: no per-part buffers, no append copy.
//  - decoder sizes the output in a first pass and allocates it exactly once
//    (no 2x reserve, no vector::insert per word, no part buffers).
#include <cstdlib>
#include <cstring>
#include <string>

static Buffer<Byte> freeBytes(const bool *used) {
  Buffer<Byte> f;
  for (int c = 255; c >= 3; c--)
    if (!used[c] && c != '\n')
      f.push_back(c);
  return f;
}
namespace lexs {
struct Entry {
  const char *key = nullptr;
  U len = 0, tag = 0, count = 0;
  int rank = -1;
};
struct Slot {
  const char *key = nullptr;
  U len = 0, tag = 0;
  int rank = -1;
};
// Scans the lower-case run starting at i (< end), returns its end and hash tag.
static inline size_t scanWord(const Byte *in, size_t i, size_t end, U &tag) {
  U h = 0;
  size_t j = i;
  while (j < end && lower(in[j]))
    h = h * 31 + in[j++];
  tag = hash32(h);
  return j;
}
template <class T>
static inline T &probe(T *t, U mask, const char *w, U len, U tag) {
  U k = tag & mask;
  while (t[k].key && (t[k].tag != tag || t[k].len != len ||
                      memcmp(t[k].key, w, len)))
    k = (k + 1) & mask;
  return t[k];
}
} // namespace lexs

// Layout: 32-byte used bitmap, nPre, words '\0'-terminated, '\0', coded text.
static Bytes lexEncode(const Bytes &in, bool shared = false,
                       bool bounded = false, bool parallel = false) {
  using namespace lexs;
  bool used[256] = {};
  for (auto c : in)
    used[c] = true;
  auto freeB = freeBytes(used);
  if (freeB.size() < 2)
    return {};
  const Byte *src = in.data();
  const char *base = (const char *)src;
  constexpr U mask = 65535;
  Buffer<Entry> table(65536);
  array<size_t, 5> cuts{};
  if (parallel) {
    cuts = boundariesFor(in, lower);
    // Merge local counts in first-occurrence order. On overflow use the
    // serial bounded counter so late hits on early words are never lost.
    array<Buffer<Entry>, 4> local;
    array<Buffer<U>, 4> order;
    array<bool, 4> full{};
    fourWay([&](unsigned k) {
      auto &t = local[k];
      t.resize(65536);
      order[k].reserve(4096);
      Entry *tp = t.data();
      for (size_t i = cuts[k], e = cuts[k + 1]; i < e;) {
        if (!lower(src[i])) {
          ++i;
          continue;
        }
        U tag;
        size_t j = scanWord(src, i, e, tag);
        if (j - i >= 2) {
          auto &x = probe(tp, mask, base + i, U(j - i), tag);
          if (!x.count++) {
            if (order[k].size() == 50000) {
              full[k] = true;
              return;
            }
            x.key = base + i;
            x.len = U(j - i);
            x.tag = tag;
            order[k].push_back(U(&x - tp));
          }
        }
        i = j;
      }
    });
    if (any_of(full.begin(), full.end(), [](bool x) { return x; }))
      return lexEncode(in, shared, bounded, false);
    unsigned distinct = 0;
    for (unsigned k = 0; k < 4; ++k) {
      for (U slot : order[k]) {
        auto &s = local[k][slot];
        auto &dst = probe(table.data(), mask, s.key, s.len, s.tag);
        if (!dst.count) {
          if (distinct == 50000) {
            if (!bounded)
              return {};
            continue;
          }
          ++distinct;
          dst.key = s.key;
          dst.len = s.len;
          dst.tag = s.tag;
        }
        dst.count += s.count;
      }
      Buffer<Entry>{}.swap(local[k]);
    }
  } else {
    unsigned distinct = 0;
    Entry *tp = table.data();
    const size_t n = in.size();
    for (size_t i = 0; i < n;) {
      if (!lower(src[i])) {
        i++;
        continue;
      }
      U tag;
      size_t j = scanWord(src, i, n, tag);
      if (j - i >= 2) {
        Entry &e = probe(tp, mask, base + i, U(j - i), tag);
        // Keep counting known words even after the table reaches its load limit.
        if (bounded && distinct >= 50000 && !e.count) {
          i = j;
          continue;
        }
        if (!e.count++) {
          if (++distinct > 50000)
            return {};
          e.key = base + i;
          e.len = U(j - i);
          e.tag = tag;
        }
      }
      i = j;
    }
  }
  int minLen = 2, minCnt = shared ? 12 : 30;
  struct Cand {
    long score;
    string_view w;
    U tag;
  };
  Buffer<Cand> cand;
  for (auto &e : table)
    if (e.key && (int)e.len >= minLen && (int)e.count >= minCnt)
      cand.push_back({-long(e.count) * long(e.len), string_view(e.key, e.len), e.tag});
  Buffer<Entry>{}.swap(table);
  auto byScore = [](const Cand &a, const Cand &b) {
    return a.score != b.score ? a.score < b.score : a.w < b.w;
  };
  int nPre = min<int>(shared ? 30 : 12, freeB.size() - 1);
  int nSingle = freeB.size() - nPre;
  size_t cap = nSingle + size_t(nPre) * nSingle;
  if (cand.size() > cap) {
    nth_element(cand.begin(), cand.begin() + cap, cand.end(), byScore);
    cand.resize(cap);
  }
  sort(cand.begin(), cand.end(), byScore);
  if (cand.size() < 16)
    return {};
  if (cand.size() > (size_t)nSingle) {
    // Group the two-byte codes by common word endings.
    sort(cand.begin() + nSingle, cand.end(), [](const Cand &a, const Cand &b) {
      return lexicographical_compare(a.w.rbegin(), a.w.rend(), b.w.rbegin(),
                                     b.w.rend());
    });
  }
  // Small rank table: only the chosen words, load factor <= 1/4.
  U rsize = 1024;
  while (rsize < cand.size() * 4)
    rsize <<= 1;
  const U rmask = rsize - 1;
  Buffer<Slot> ranks(rsize);
  U maxLen = 0;
  for (size_t k = 0; k < cand.size(); k++) {
    auto &c = cand[k];
    auto &s = probe(ranks.data(), rmask, c.w.data(), U(c.w.size()), c.tag);
    s.key = c.w.data();
    s.len = U(c.w.size());
    s.tag = c.tag;
    s.rank = int(k);
    maxLen = max<U>(maxLen, s.len);
  }
  // Code byte(s) per rank, precomputed.
  Buffer<array<Byte, 2>> code(cand.size());
  for (size_t k = 0; k < cand.size(); k++) {
    if ((int)k < nSingle)
      code[k] = {freeB[k], 0};
    else {
      size_t r = k - nSingle;
      code[k] = {freeB[nSingle + r / nSingle], freeB[r % nSingle]};
    }
  }
  size_t head = 32 + 1 + 2;
  for (auto &c : cand)
    head += c.w.size() + 1;
  Bytes out(head + in.size());
  Byte *o = out.data();
  for (int b = 0; b < 32; b++) {
    Byte x = 0;
    for (int k = 0; k < 8; k++)
      x |= used[b * 8 + k] << k;
    *o++ = x;
  }
  *o++ = nPre;
  for (auto &c : cand) {
    memcpy(o, c.w.data(), c.w.size());
    o += c.w.size();
    *o++ = 0;
  }
  *o++ = 0;
  *o++ = 0; // reserved
  const Slot *rt = ranks.data();
  const auto *cd = code.data();
  const int ns = nSingle;
  // Writes the coded text of in[begin,end) at dst, returns bytes written.
  auto substitute = [&](Byte *dst, size_t begin, size_t end) -> size_t {
    Byte *d = dst;
    for (size_t i = begin; i < end;) {
      Byte c = src[i];
      if (!lower(c)) {
        *d++ = c;
        ++i;
        continue;
      }
      U tag;
      size_t j = scanWord(src, i, end, tag);
      U len = U(j - i);
      int r = -1;
      if (len >= 2 && len <= maxLen)
        r = probe(rt, rmask, base + i, len, tag).rank;
      if (r < 0) {
        memcpy(d, src + i, len);
        d += len;
      } else {
        d[0] = cd[r][0];
        d[1] = cd[r][1];
        d += r < ns ? 1 : 2;
      }
      i = j;
    }
    return d - dst;
  };
  size_t body = head;
  if (parallel) {
    // Coded text never exceeds its source, so region k starts at its source
    // offset and is compacted afterwards.
    array<size_t, 4> got{};
    fourWay([&](unsigned k) {
      got[k] = substitute(out.data() + head + cuts[k], cuts[k], cuts[k + 1]);
    });
    body += got[0];
    for (unsigned k = 1; k < 4; ++k) {
      if (got[k])
        memmove(out.data() + body, out.data() + head + cuts[k], got[k]);
      body += got[k];
    }
  } else
    body += substitute(o, 0, in.size());
  out.resize(body);
  return out;
}
struct LexTables {
  Buffer<string_view> words;
  int single[256], pre[256];
  int nSingle;
  size_t p;
};
static void lexParse(const Bytes &in, LexTables &t) {
  auto &words = t.words;
  auto &single = t.single;
  auto &pre = t.pre;
  if (in.size() < 34)
    throw runtime_error("bad lex");
  bool used[256];
  for (int c = 0; c < 256; c++)
    used[c] = in[c / 8] >> (c % 8) & 1;
  auto freeB = freeBytes(used);
  size_t p = 32;
  int nPre = in[p++];
  if (nPre >= (int)freeB.size())
    throw runtime_error("bad lex");
  int nSingle = t.nSingle = freeB.size() - nPre;
  while (true) {
    if (p >= in.size())
      throw runtime_error("bad lex");
    if (in[p] == 0) {
      p++;
      break;
    }
    size_t q = p;
    while (q < in.size() && in[q])
      q++;
    words.emplace_back(reinterpret_cast<const char *>(in.data() + p), q - p);
    p = q + 1;
  }
  if (in.at(p++))
    throw runtime_error("invalid flags");
  fill(single, single + 256, -1);
  fill(pre, pre + 256, -1);
  for (int k = 0; k < nSingle; k++)
    single[freeB[k]] = k;
  for (int k = 0; k < nPre; k++)
    pre[freeB[nSingle + k]] = k;
  t.p = p;
}
namespace lexs {
// Flat decode tables: one lookup per code byte.
struct Dec {
  Buffer<U> off, len; // into in
  int single[256], pre[256];
  int nSingle;
  size_t nWords;
  const Byte *base;
  explicit Dec(const Bytes &in, const LexTables &t) : base(in.data()) {
    nWords = t.words.size();
    off.resize(nWords);
    len.resize(nWords);
    for (size_t k = 0; k < nWords; k++) {
      off[k] = U((const Byte *)t.words[k].data() - base);
      len[k] = U(t.words[k].size());
    }
    memcpy(single, t.single, sizeof single);
    memcpy(pre, t.pre, sizeof pre);
    nSingle = t.nSingle;
  }
  // Returns decoded size of in[b,e), or SIZE_MAX on a malformed region.
  // error: 0 ok, 1 bad lex, 2 oversize (serial reporting).
  size_t measure(const Byte *in, size_t b, size_t e, size_t cap, int &error) const {
    size_t n = 0;
    error = 0;
    for (size_t p = b; p < e;) {
      Byte c = in[p++];
      long idx = -1;
      if (single[c] >= 0)
        idx = single[c];
      else if (pre[c] >= 0) {
        if (p >= e || single[in[p]] < 0) {
          error = 1;
          return SIZE_MAX;
        }
        idx = nSingle + long(pre[c]) * nSingle + single[in[p++]];
      }
      if (idx < 0) {
        ++n;
        continue;
      }
      if (idx >= (long)nWords) {
        error = 1;
        return SIZE_MAX;
      }
      if (n + len[idx] > cap) {
        error = 2;
        return SIZE_MAX;
      }
      n += len[idx];
    }
    return n;
  }
  // Writes in[b,e) decoded at dst (already validated by measure).
  void write(const Byte *in, size_t b, size_t e, Byte *dst) const {
    Byte *d = dst;
    const U *O = off.data(), *N = len.data();
    for (size_t p = b; p < e;) {
      Byte c = in[p++];
      long idx;
      if (single[c] >= 0)
        idx = single[c];
      else if (pre[c] >= 0)
        idx = nSingle + long(pre[c]) * nSingle + single[in[p++]];
      else {
        *d++ = c;
        continue;
      }
      U l = N[idx];
      memcpy(d, base + O[idx], l);
      d += l;
    }
  }
};
static size_t unfoldRaw(Byte *in, size_t n) {
  size_t written = 0;
  int cap = 0;
  for (size_t p = 0; p < n; ++p) {
    Byte c = in[p];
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
  return written;
}
} // namespace lexs
static Bytes lexDecode(const Bytes &in) {
  LexTables t;
  lexParse(in, t);
  lexs::Dec d(in, t);
  int err;
  size_t n = d.measure(in.data(), t.p, in.size(), size_t(1) << 28, err);
  if (err == 1)
    throw runtime_error("bad lex");
  if (err == 2)
    throw runtime_error("oversize");
  Bytes out(n);
  d.write(in.data(), t.p, in.size(), out.data());
  return out;
}

// Decode four regions of the coded stream concurrently, then case-restore
// each region in place when requested. A region starts at a literal byte that
// is not lower case, not a case marker and not a code byte, and the byte before
// it is not a two-byte prefix, so every token and every case run stays inside
// one region. Any anomaly reruns the serial path, which keeps its exact errors.
static bool lexDecodeParallel(const Bytes &in, Bytes &result, bool restore) {
  LexTables t;
  lexParse(in, t);
  size_t begin = t.p;
  const int *single = t.single, *pre = t.pre;
  auto cutOK = [&](size_t q) {
    Byte c = in[q];
    return !lower(c) && c != 1 && c != 2 && single[c] < 0 && pre[c] < 0 &&
           pre[in[q - 1]] < 0;
  };
  array<size_t, 5> cuts{begin, 0, 0, 0, in.size()};
  size_t len = in.size() - begin;
  for (unsigned i = 1; i < 4; ++i) {
    size_t q = max(cuts[i - 1], begin + len * i / 4);
    if (q <= begin)
      q = begin + 1;
    size_t limit = min(in.size(), q + 65536);
    while (q < limit && !cutOK(q))
      ++q;
    if (q >= limit)
      return false;
    cuts[i] = q;
  }
  lexs::Dec d(in, t);
  const size_t cap = size_t(1) << 28;
  array<size_t, 4> sz{};
  array<bool, 4> bad{};
  fourWay([&](unsigned k) {
    int err;
    sz[k] = d.measure(in.data(), cuts[k], cuts[k + 1], cap, err);
    bad[k] = err != 0;
  });
  size_t total = 0;
  for (unsigned k = 0; k < 4; ++k) {
    if (bad[k])
      return false;
    total += sz[k];
  }
  if (total > cap)
    return false;
  array<size_t, 5> at{};
  for (unsigned k = 0; k < 4; ++k)
    at[k + 1] = at[k] + sz[k];
  Bytes out(total);
  array<size_t, 4> kept{};
  fourWay([&](unsigned k) {
    Byte *dst = out.data() + at[k];
    d.write(in.data(), cuts[k], cuts[k + 1], dst);
    kept[k] = restore ? lexs::unfoldRaw(dst, sz[k]) : sz[k];
  });
  if (restore) {
    size_t w = kept[0];
    for (unsigned k = 1; k < 4; ++k) {
      if (w != at[k] && kept[k])
        memmove(out.data() + w, out.data() + at[k], kept[k]);
      w += kept[k];
    }
    out.resize(w);
  }
  result.swap(out);
  return true;
}
