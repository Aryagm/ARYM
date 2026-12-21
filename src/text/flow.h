#pragma once
// Reversible paragraph re-flow: hard-wrapped paragraphs become one line, and
// each inter-word gap carries one modelled bit (space or line break).
#include "common.h"
#include <cmath>
struct Para {
  size_t a, b;
  bool sep;
};
static Buffer<Para> split(const Bytes &d, const Bytes &nl) {
  Buffer<Para> v;
  size_t i = 0, start = 0, k = nl.size();
  auto at = [&](size_t p) {
    return p + k <= d.size() && equal(nl.begin(), nl.end(), d.begin() + p);
  };
  while (i < d.size()) {
    if (at(i) && at(i + k)) {
      size_t j = i;
      while (at(j))
        j += k;
      v.push_back({start, i, false});
      v.push_back({i, j, true});
      i = start = j;
    } else
      i++;
  }
  v.push_back({start, d.size(), false});
  return v;
}
struct Word {
  U off, len : 31, brk : 1;
};
struct Flow {
  U W;
  Buffer<array<U, 2>> c = Buffer<array<U, 2>>(512, array<U, 2>{1, 1});
  int ctx(U cur, const Byte *w, U wl, const Byte *pw, U pwl, int verse,
          bool first) {
    bool pred = cur + 1 + wl > W;
    bool nc = upper(w[0]) || w[0] == 0xE2;
    Byte lc = pw[pwl - 1];
    bool pc = lc == '.' || lc == ',' || lc == ';' || lc == ':' || lc == '!' ||
              lc == '?';
    U lb = pred ? 0 : min<U>(cur / 8, 9);
    return pred | nc << 1 | pc << 2 | lb << 3 | verse << 7 | first << 8;
  }
};
static bool okLine(const Byte *s, size_t n) {
  if (!n || s[0] == ' ' || s[n - 1] == ' ')
    return false;
  for (size_t i = 0; i < n; i++) {
    if (s[i] == '\r' || s[i] == '\n')
      return false;
    if (s[i] == ' ' && s[i + 1] == ' ')
      return false;
  }
  return true;
}
static bool capsWord(const Byte *s, size_t n) {
  bool u = false;
  for (size_t i = 0; i < n; i++) {
    if (lower(s[i]))
      return false;
    u |= upper(s[i]);
  }
  return u;
}
// Walk one candidate paragraph of words; f(ctx) returns the break bit.
template <class F>
static void walk(Flow &fl, const Byte *d, const Word *w, size_t n, F f) {
  U cur = w[0].len;
  int verse = 0;
  bool caps = capsWord(d + w[0].off, w[0].len);
  for (size_t i = 1; i < n; i++) {
    int x = fl.ctx(cur, d + w[i].off, w[i].len, d + w[i - 1].off, w[i - 1].len,
                   verse, i == 1 && caps);
    bool act = f(x, i);
    if (act)
      verse = cur + 12 < fl.W;
    cur = act ? w[i].len : cur + 1 + w[i].len;
  }
}
static int prob(array<U, 2> &c) {
  return max(1, min(65535, int((uint64_t(c[1]) << 16) / (c[0] + c[1]))));
}
static void bump(array<U, 2> &c, bool b) {
  c[b] += 2;
  if (c[0] + c[1] > 1000) {
    c[0] = (c[0] + 1) / 2;
    c[1] = (c[1] + 1) / 2;
  }
}
// Returns {joined text, side stream}; empty side+flag false when not worth it.
static bool layoutEncode(const Bytes &d, Bytes &joined, Bytes &side,
                         Byte &nlKind, Byte &width) {
  bool crlf = false;
  size_t a = 0, b = 0;
  for (size_t i = 0; i < d.size(); i++)
    if (d[i] == '\n') {
      b++;
      a += i && d[i - 1] == '\r';
    }
  crlf = a * 2 > b;
  Bytes nl = crlf ? Bytes{'\r', '\n'} : Bytes{'\n'};
  auto ps = split(d, nl);
  Buffer<Word> words;
  words.reserve(d.size() / 5);
  Buffer<array<size_t, 2>> cand(ps.size(),
                                {0, 0}); // word range; empty = not candidate
  Buffer<bool> isc(ps.size());
  size_t breaks = 0;
  for (size_t k = 0; k < ps.size(); k++) {
    auto [s, e, sep] = ps[k];
    if (sep || s == e)
      continue;
    size_t first = words.size(), br = 0;
    bool ok = true;
    for (size_t ls = s;;) {
      size_t le = ls;
      while (le < e && !(le + nl.size() <= e &&
                         equal(nl.begin(), nl.end(), d.begin() + le)))
        le++;
      if (!okLine(&d[ls], le - ls)) {
        ok = false;
        break;
      }
      size_t ws = ls;
      for (size_t q = ls; q <= le; q++)
        if (q == le || d[q] == ' ') {
          bool b = q == le && le < e;
          words.push_back({U(ws), U(q - ws), b});
          br += b;
          ws = q + 1;
        }
      if (le == e)
        break;
      ls = le + nl.size();
    }
    if (!ok) {
      words.resize(first);
      continue;
    }
    isc[k] = true;
    breaks += br;
    cand[k] = {first, words.size()};
  }
  if (breaks < 200)
    return false;
  auto run = [&](Flow &fl, auto code, size_t limit = SIZE_MAX) {
    for (size_t k = 0; k < ps.size(); k++)
      if (isc[k] && cand[k][0] < limit && cand[k][1] - cand[k][0] > 1) {
        const Word *w = &words[cand[k][0]];
        walk(fl, d.data(), w, cand[k][1] - cand[k][0], [&](int x, size_t i) {
          auto &c = fl.c[x];
          bool act = w[i - 1].brk;
          code(c, act);
          bump(c, act);
          return act;
        });
      }
  };
  double bestBits = 1e18;
  U bestW = 0;
  for (U W = 66; W <= 78; W += 1) {
    Flow fl{W};
    double bits = 0;
    run(
        fl,
        [&](array<U, 2> &c, bool act) {
          int p = prob(c);
          bits -= log2((act ? p : 65536 - p) / 65536.0);
        },
        12000);
    if (bits < bestBits)
      bestBits = bits, bestW = W;
  }

  Flow fl{bestW};
  Range rc{0, ~0u, 0, 0, side};
  run(fl, [&](array<U, 2> &c, bool act) { rc.bit<false>(act, prob(c)); });
  for (int i = 0; i < 4; i++)
    side.push_back(rc.lo >> 24), rc.lo <<= 8;
  if (side.size() * 8 > 0.91 * breaks)
    return false;
  joined.reserve(d.size());
  for (size_t k = 0; k < ps.size(); k++) {
    auto [s, e, sep] = ps[k];
    if (!isc[k]) {
      joined.insert(joined.end(), d.begin() + s, d.begin() + e);
      continue;
    }
    for (size_t i = cand[k][0]; i < cand[k][1]; i++) {
      if (i > cand[k][0])
        joined.push_back(' ');
      joined.insert(joined.end(), d.begin() + words[i].off,
                    d.begin() + words[i].off + words[i].len);
    }
  }
  nlKind = crlf;
  width = bestW;
  return true;
}
static Bytes layoutDecode(const Bytes &j, Bytes &side, Byte crlf, Byte width) {
  Bytes nl = crlf ? Bytes{'\r', '\n'} : Bytes{'\n'};
  auto ps = split(j, nl);
  Flow fl{width};
  Range rc{0, ~0u, 0, 0, side};
  for (int i = 0; i < 4; i++)
    rc.x = rc.x << 8 | rc.read();
  Bytes out;
  out.reserve(j.size() + j.size() / 16);
  Buffer<Word> w;
  for (auto [s, e, sep] : ps) {
    if (sep || s == e || !okLine(&j[s], e - s)) {
      out.insert(out.end(), j.begin() + s, j.begin() + e);
      continue;
    }
    w.clear();
    size_t ws = s;
    for (size_t q = s; q <= e; q++)
      if (q == e || j[q] == ' ') {
        w.push_back({U(ws), U(q - ws), 0});
        ws = q + 1;
      }
    out.insert(out.end(), j.begin() + w[0].off,
               j.begin() + w[0].off + w[0].len);
    if (w.size() > 1)
      walk(fl, j.data(), w.data(), w.size(), [&](int x, size_t i) {
        auto &c = fl.c[x];
        bool act = rc.bit<true>(0, prob(c));
        bump(c, act);
        if (act)
          out.insert(out.end(), nl.begin(), nl.end());
        else
          out.push_back(' ');
        out.insert(out.end(), j.begin() + w[i].off,
                   j.begin() + w[i].off + w[i].len);
        return act;
      });
  }
  return out;
}
