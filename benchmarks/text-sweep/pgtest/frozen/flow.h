#pragma once
// Reversible paragraph re-flow: hard-wrapped paragraphs become one line, and
// each inter-word gap carries one modelled bit (space or line break).
#include "common.h"
#include <cmath>
#include <cstring>
#include <future>
struct Para {
  size_t a, b;
  bool sep;
};
static Buffer<Para> split(const Bytes &d, const Bytes &nl) {
  Buffer<Para> v;
  size_t i = 0, start = 0, k = nl.size(), n = d.size();
  const Byte *p0 = d.data(), *q = nl.data();
  auto at = [&](size_t p) {
    return p + k <= n && p0[p] == q[0] && (k == 1 || p0[p + 1] == q[1]);
  };
  while (i < n) {
    // Only positions holding nl[0] can start a separator.
    const void *f = memchr(p0 + i, q[0], n - i);
    if (!f)
      break;
    i = size_t((const Byte *)f - p0);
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
                         Byte &nlKind, Byte &width, bool parallel = false) {
  // Parallel fan-out: at most 4 concurrent workers (main thread included).
  constexpr size_t T = 4;
  auto fan = [&](size_t n, auto f) {
    if (!parallel || n < 2) {
      for (size_t c = 0; c < n; c++)
        f(c);
      return;
    }
    future<void> fs[T];
    for (size_t c = 1; c < n; c++)
      fs[c] = async(launch::async, f, c);
    f(0);
    for (size_t c = 1; c < n; c++)
      fs[c].get();
  };
  bool crlf = false;
  size_t a = 0, b = 0;
  {
    size_t na[T] = {}, nb[T] = {}, n = d.size(), parts = parallel ? T : 1;
    const Byte *p = d.data();
    fan(parts, [&](size_t c) {
      size_t i = n * c / parts, e = n * (c + 1) / parts, la = 0, lb = 0;
      while (i < e) {
        const void *f = memchr(p + i, '\n', e - i);
        if (!f)
          break;
        i = size_t((const Byte *)f - p);
        lb++;
        la += i && p[i - 1] == '\r';
        i++;
      }
      na[c] = la, nb[c] = lb;
    });
    for (size_t c = 0; c < parts; c++)
      a += na[c], b += nb[c];
  }
  crlf = a * 2 > b;
  Bytes nl = crlf ? Bytes{'\r', '\n'} : Bytes{'\n'};
  auto ps = split(d, nl);
  constexpr int MW = 255, K = 6;
  Buffer<array<size_t, 2>> cand(ps.size(),
                                {0, 0}); // word range; empty = not candidate
  Buffer<Byte> isc(ps.size(), 0);      // bytes: written concurrently
  // Paragraph chunks balanced by byte position.
  size_t parts = parallel && ps.size() >= 4 * T ? T : 1;
  size_t kb[T + 1];
  kb[0] = 0, kb[parts] = ps.size();
  for (size_t c = 1; c < parts; c++) {
    size_t target = d.size() * c / parts;
    kb[c] = size_t(lower_bound(ps.begin() + kb[c - 1], ps.end(), target,
                               [](const Para &p, size_t t) { return p.a < t; }) -
                   ps.begin());
  }
  Buffer<Word> pw[T];
  size_t pbreaks[T] = {};
  array<int64_t, MW + 2> pdiff[T] = {};
  // Parse paragraphs [k0,k1) into words (indices local to `words`) and
  // accumulate width votes. A break after a line of length `cur` before a word
  // of length `wl` is consistent with W in [cur, cur+wl]; a non-break is
  // consistent with W >= cur+1+wl. Votes accumulate in a difference array over
  // the storable widths (width is one byte).
  fan(parts, [&](size_t c) {
    size_t k0 = kb[c], k1 = kb[c + 1], breaks = 0;
    Buffer<Word> &words = pw[c];
    auto &diff = pdiff[c];
    size_t span = k1 > k0 ? (k1 < ps.size() ? ps[k1].a : d.size()) - ps[k0].a
                          : 0;
    words.reserve(span / 5);
    for (size_t k = k0; k < k1; k++) {
      auto [s, e, sep] = ps[k];
      if (sep || s == e)
        continue;
      size_t first = words.size(), br = 0;
      bool ok = true;
      for (size_t ls = s;;) {
        size_t le = ls;
        for (;;) {
          const void *f = memchr(d.data() + le, nl[0], e - le);
          if (!f) {
            le = e;
            break;
          }
          le = size_t((const Byte *)f - d.data());
          if (le + nl.size() <= e && (nl.size() == 1 || d[le + 1] == nl[1]))
            break;
          le++;
        }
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
      isc[k] = 1;
      breaks += br;
      cand[k] = {first, words.size()};
      size_t n = words.size() - first;
      if (n > 1) {
        const Word *w = &words[first];
        size_t cur = w[0].len;
        auto vote = [&](size_t lo, size_t hi) {
          if (lo > MW)
            return;
          diff[lo]++;
          diff[min<size_t>(hi, MW) + 1]--;
        };
        for (size_t i = 1; i < n; i++) {
          size_t wl = w[i].len;
          if (w[i - 1].brk) {
            vote(cur, cur + wl);
            cur = wl;
          } else {
            vote(cur + 1 + wl, MW);
            cur += 1 + wl;
          }
        }
      }
    }
    pbreaks[c] = breaks;
  });
  size_t breaks = 0;
  array<int64_t, MW + 2> diff{};
  for (size_t c = 0; c < parts; c++) {
    breaks += pbreaks[c];
    for (int W = 0; W < MW + 2; W++)
      diff[W] += pdiff[c][W];
  }
  if (breaks < 200)
    return false;
  // Concatenate chunk word lists and rebase their paragraph ranges.
  Buffer<Word> words;
  if (parts == 1)
    words.swap(pw[0]);
  else {
    size_t off[T + 1] = {};
    for (size_t c = 0; c < parts; c++)
      off[c + 1] = off[c] + pw[c].size();
    words.resize(off[parts]);
    fan(parts, [&](size_t c) {
      if (!pw[c].empty())
        memcpy(&words[off[c]], pw[c].data(), pw[c].size() * sizeof(Word));
      Buffer<Word>{}.swap(pw[c]);
      if (off[c])
        for (size_t k = kb[c]; k < kb[c + 1]; k++)
          if (isc[k])
            cand[k][0] += off[c], cand[k][1] += off[c];
    });
  }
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
  // The best few vote-derived widths are scored exactly with the adaptive
  // model.
  // Agreement per width. Greedy wrapping at W0 agrees with every gap on a
  // plateau [longest line, shortest overflow]; scoring differs inside it only
  // through the verse context, so try just plateau edges (left edge first).
  array<int64_t, MW + 2> agree{};
  for (int W = 1; W <= MW; W++)
    agree[W] = agree[W - 1] + diff[W];
  Buffer<array<int64_t, 3>> edges; // {-agreement, rightEdgeOnly, W}
  for (int W = 1; W <= MW; W++) {
    bool l = W == 1 || agree[W - 1] != agree[W];
    bool r = W == MW || agree[W + 1] != agree[W];
    if ((l || r) && agree[W] > 0)
      edges.push_back({-agree[W], r && !l, W});
  }
  sort(edges.begin(), edges.end());
  Buffer<U> widths;
  for (auto &e : edges) {
    if (widths.size() >= K)
      break;
    widths.push_back(U(e[2]));
  }
  if (widths.empty())
    return false;
  double wbits[K];
  size_t nw = widths.size(), wparts = min(nw, T);
  fan(wparts, [&](size_t c) {
    for (size_t j = c; j < nw; j += wparts) {
      Flow fl{widths[j]};
      double bits = 0;
      run(
          fl,
          [&](array<U, 2> &c, bool act) {
            int p = prob(c);
            bits -= log2((act ? p : 65536 - p) / 65536.0);
          },
          12000);
      wbits[j] = bits;
    }
  });
  double bestBits = 1e18;
  U bestW = widths[0];
  for (size_t j = 0; j < nw; j++)
    if (wbits[j] < bestBits)
      bestBits = wbits[j], bestW = widths[j];

  auto join = [&] {
    joined.reserve(d.size());
    for (size_t k=0;k<ps.size();++k) {
      auto [s,e,sep]=ps[k];
      if (isc[k]) {
        for (size_t i=cand[k][0]; i<cand[k][1]; ++i) {
          if (!words[i].brk) continue;
          size_t pos=words[i].off+words[i].len;
          joined.insert(joined.end(),d.begin()+s,d.begin()+pos);
          joined.push_back(' ');
          s=pos+nl.size();
        }
      }
      joined.insert(joined.end(),d.begin()+s,d.begin()+e);
    }
  };
  future<void> joining;
  if (parallel) joining=async(launch::async,join);
  Flow fl{bestW};
  Range rc{0, ~0u, 0, 0, side};
  run(fl, [&](array<U, 2> &c, bool act) { rc.bit<false>(act, prob(c)); });
  for (int i = 0; i < 4; i++)
    side.push_back(rc.lo >> 24), rc.lo <<= 8;
  if (side.size() * 8 > 0.91 * breaks)
    return false;
  if (parallel) joining.get();
  else join();
  nlKind = crlf;
  width = bestW;
  return true;
}
static Bytes layoutDecode(const Bytes &j, Bytes &side, Byte crlf, Byte width, bool parallel=false) {
  Bytes nl = crlf ? Bytes{'\r', '\n'} : Bytes{'\n'};
  auto ps = split(j, nl);
  Flow fl{width};
  Range rc{0, ~0u, 0, 0, side};
  for (int i = 0; i < 4; i++)
    rc.x = rc.x << 8 | rc.read();
  Bytes out;
  out.reserve(j.size() + j.size() / 16);
  // Parse independent paragraphs concurrently, then consume their break
  // decisions in order because all paragraphs share one range coder.
  struct Parsed {
    Buffer<Word> words;
    Buffer<array<size_t, 2>> ranges;
  };
  auto parse = [&](Parsed &part, size_t begin, size_t end) {
    for (size_t k=begin; k<end; ++k) {
      auto [s,e,sep]=ps[k];
      if (sep || s==e || !okLine(j.data()+s,e-s)) continue;
      size_t first=part.words.size(), ws=s;
      for (size_t q=s; q<=e; ++q) {
        if (q!=e && j[q]!=' ') continue;
        part.words.push_back({U(ws),U(q-ws),0});
        ws=q+1;
      }
      if (part.words.size()>first+1)
        part.ranges.push_back({first,part.words.size()-first});
    }
  };
  size_t copied=0;
  auto consume = [&](const Parsed &part) {
    for (auto [first,n]:part.ranges) {
      const Word *w=part.words.data()+first;
      walk(fl,j.data(),w,n,[&](int x,size_t i) {
        auto &c=fl.c[x];
        bool act=rc.bit<true>(0,prob(c));
        bump(c,act);
        if (act) {
          size_t next=w[i].off;
          out.insert(out.end(),j.begin()+copied,j.begin()+next-1);
          out.insert(out.end(),nl.begin(),nl.end());
          copied=next;
        }
        return act;
      });
    }
  };
  // Bound scratch space per batch, except for a single long paragraph.
  for (size_t begin=0; begin<ps.size();) {
    size_t end=begin+1;
    while (end<ps.size() && ps[end].b-ps[begin].a <= (4u<<20)) ++end;
    if (parallel && end-begin>=8 && ps[end-1].b-ps[begin].a >= (1u<<19)) {
      array<Parsed,4> parts;
      fourWay([&](unsigned k){
        parse(parts[k],begin+(end-begin)*k/4,begin+(end-begin)*(k+1)/4);
      });
      for (auto &part:parts) consume(part);
    } else {
      Parsed part;
      parse(part,begin,end);
      consume(part);
    }
    begin=end;
  }
  out.insert(out.end(),j.begin()+copied,j.end());
  return out;
}
