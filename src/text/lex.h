#pragma once
#include <cstdlib>
#include <string>
#include <unordered_map>

static Buffer<Byte> freeBytes(const bool *used) {
  Buffer<Byte> f;
  for (int c = 255; c >= 3; c--)
    if (!used[c] && c != '\n')
      f.push_back(c);
  return f;
}
// Layout: 32-byte used bitmap, nPre, words '\0'-terminated, '\0', coded text.
static Bytes lexEncode(const Bytes &in, bool shared = false) {
  bool used[256] = {};
  for (auto c : in)
    used[c] = true;
  auto freeB = freeBytes(used);
  if (freeB.size() < 2)
    return {};
  // Store slices into the immutable input. Reuse the same slots for encoding.
  struct Entry {
    string_view key;
    U count = 0;
    int rank = -1;
  };
  Buffer<Entry> table(65536);
  auto lookup = [&](size_t i, size_t j) -> Entry & {
    string_view w((const char *)in.data() + i, j - i);
    U h = 0;
    for (size_t z = i; z < j; z++)
      h = h * 31 + in[z];
    size_t k = hash32(h) & 65535;
    while (!table[k].key.empty() && table[k].key != w)
      k = (k + 1) & 65535;
    return table[k];
  };
  unsigned distinct = 0;
  for (size_t i = 0; i < in.size();) {
    if (!lower(in[i])) {
      i++;
      continue;
    }
    size_t j = i;
    while (j < in.size() && lower(in[j]))
      j++;
    if (j - i >= 2) {
      Entry &e = lookup(i, j);
      if (!e.count++) {
        if (++distinct > 50000)
          return {};
        e.key = string_view((const char *)in.data() + i, j - i);
      }
    }
    i = j;
  }
  int minLen = 2, minCnt = shared ? 12 : 30;
  Buffer<pair<long, string_view>> cand;
  for (auto &[w, n, rank] : table)
    if ((int)w.size() >= minLen && (int)n >= minCnt)
      cand.push_back({-long(n) * long(w.size()), w});
  sort(cand.begin(), cand.end());
  int nPre = min<int>(shared ? 30 : 12, freeB.size() - 1);
  int nSingle = freeB.size() - nPre;
  size_t cap = nSingle + size_t(nPre) * nSingle;
  if (cand.size() > cap)
    cand.resize(cap);
  if (cand.size() < 16)
    return {};
  if (cand.size() > nSingle) {
    // Group the two-byte codes by common word endings.
    sort(cand.begin() + nSingle, cand.end(), [](const auto &a, const auto &b) {
      return lexicographical_compare(a.second.rbegin(), a.second.rend(),
                                     b.second.rbegin(), b.second.rend());
    });
  }
  for (size_t k = 0; k < cand.size(); k++) {
    auto w = cand[k].second;
    auto i = w.data() - (const char *)in.data();
    lookup(i, i + w.size()).rank = k;
  }
  Bytes out;
  out.reserve(in.size());
  for (int b = 0; b < 32; b++) {
    Byte x = 0;
    for (int k = 0; k < 8; k++)
      x |= used[b * 8 + k] << k;
    out.push_back(x);
  }
  out.push_back(nPre);
  for (auto &[n, w] : cand) {
    out.insert(out.end(), w.begin(), w.end());
    out.push_back(0);
  }
  out.push_back(0);
  out.push_back(0); // reserved
  for (size_t i = 0; i < in.size();) {
    if (!lower(in[i])) {
      out.push_back(in[i++]);
      continue;
    }
    size_t j = i;
    while (j < in.size() && lower(in[j]))
      j++;
    int r = j - i < 2 ? -1 : lookup(i, j).rank;
    if (r < 0)
      out.insert(out.end(), in.begin() + i, in.begin() + j);
    else if (r < nSingle)
      out.push_back(freeB[r]);
    else {
      r -= nSingle;
      out.push_back(freeB[nSingle + r / nSingle]);
      out.push_back(freeB[r % nSingle]);
    }
    i = j;
  }
  return out;
}
static Bytes lexDecode(const Bytes &in) {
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
  int nSingle = freeB.size() - nPre;
  Buffer<string> words;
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
    words.emplace_back((char *)&in[p], q - p);
    p = q + 1;
  }
  if (in.at(p++))
    throw runtime_error("invalid flags");
  int single[256], pre[256];
  fill(single, single + 256, -1);
  fill(pre, pre + 256, -1);
  for (int k = 0; k < nSingle; k++)
    single[freeB[k]] = k;
  for (int k = 0; k < nPre; k++)
    pre[freeB[nSingle + k]] = k;
  Bytes out;
  out.reserve(in.size() * 2);
  while (p < in.size()) {
    Byte c = in[p++];
    long idx = -1;
    if (single[c] >= 0)
      idx = single[c];
    else if (pre[c] >= 0) {
      if (p >= in.size() || single[in[p]] < 0)
        throw runtime_error("bad lex");
      idx = nSingle + long(pre[c]) * nSingle + single[in[p++]];
    }
    if (idx < 0) {
      out.push_back(c);
      continue;
    }
    if (idx >= (long)words.size())
      throw runtime_error("bad lex");
    if (out.size() + words[idx].size() > (1u << 28))
      throw runtime_error("oversize");
    out.insert(out.end(), words[idx].begin(), words[idx].end());
  }
  return out;
}
