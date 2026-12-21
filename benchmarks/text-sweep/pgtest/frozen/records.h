#pragma once
#include <future>
#include <thread>
#include <unordered_map>

// Encode or decode independent streams, retaining their original order.
template <bool dec>
static Bytes recordStreams(const Bytes &input, const vector<size_t> &cuts,
                           bool bypass = false, U at = 0) {
  // A nonzero `at` seeds streams 1.. from stream 0's model after `at` bytes.
  Share<Compact> share;
  share.at = at;
  Share<Compact> *seed = at ? &share : nullptr;
  auto work = [&](size_t i) {
    // Version 2/4 streams already have interleaved length words. Slice
    // the source directly instead of copying all streams into a temporary.
    Bytes part(input.begin() + cuts[i] + (dec ? 4 : 0),
               input.begin() + cuts[i + 1]);
    if constexpr (dec)
      return decode<Compact>(part, seed, i == 0);
    return encode<Compact>(part, bypass, seed, i == 0);
  };
  vector<future<Bytes>> tasks;
  Bytes first;
  // Release waiting consumers even if launching a worker or allocating
  // the producer's input slice fails before the mixer runs.
  tasks.reserve(cuts.size() - 2);
  try {
    for (size_t i = 1; i + 1 < cuts.size(); ++i)
      tasks.push_back(async(launch::async, work, i));
    first = work(0);
  } catch (...) {
    if (seed)
      seed->publish(nullptr);
    throw;
  }
  Bytes output;
  auto append = [&](const Bytes &part) {
    if constexpr (!dec)
      put(output, part.size());
    output.insert(output.end(), part.begin(), part.end());
  };
  append(first);
  Bytes{}.swap(first);
  for (auto &task : tasks)
    append(task.get());
  return output;
}

// Reassign field IDs to cluster columns of similar values. The permutation
// is implicit in the reordered dictionary and rewritten layout.
static void groupColumns(vector<Bytes> &columns, Bytes &dict, Bytes &shape) {
  vector<pair<unsigned, size_t>> order;
  vector<pair<size_t, size_t>> ranges;
  size_t off = 0;
  for (size_t i = 0; i < columns.size(); ++i) {
    const auto &v = columns[i];
    size_t n = min<size_t>(v.size(), 8192), digits = 0, high = 0, slash = 0,
           letters = 0;
    for (size_t j = 0; j < n; ++j) {
      Byte c = v[j];
      digits += c >= '0' && c <= '9';
      high += c >= 128;
      slash += c == '/';
      letters += upper(c) || lower(c);
    }
    unsigned type = high * 10 > n     ? 4
                    : slash * 40 > n  ? 3
                    : digits * 3 > n  ? 2
                    : letters * 3 > n ? 1
                                      : 0;
    order.emplace_back(type, i);
    size_t end = find(dict.begin() + off, dict.end(), '\n') - dict.begin() + 1;
    ranges.emplace_back(off, end);
    off = end;
  }
  sort(order.begin(), order.end());
  array<Byte, 256> remap{};
  Bytes keys;
  vector<Bytes> sorted;
  for (auto [type, id] : order) {
    sorted.push_back(std::move(columns[id]));
    remap[id + 1] = Byte(sorted.size());
    auto [a, b] = ranges[id];
    keys.insert(keys.end(), dict.begin() + a, dict.begin() + b);
  }
  for (size_t i = 0; i < shape.size();) {
    if (shape[i]) {
      shape[i] = remap[shape[i]];
      i += 2;
    } else
      i = find(shape.begin() + i + 1, shape.end(), '\n') - shape.begin() + 1;
  }
  columns.swap(sorted);
  dict.swap(keys);
}

// Reorder line-oriented fields without parsing or reserializing their values.
// A zero tag carries a literal line. Other tags carry an indentation byte
// and consume one line from the corresponding field's column.
static Bytes packRecords(const Bytes &src, unsigned groups,
                         bool autoPlan = false, bool bypass = false,
                         bool share = false) {
  if (src.size() < 4096 || src.size() > (1u << 27))
    return {};
  size_t sample = min<size_t>(32768, src.size());
  if (count(src.begin(), src.begin() + sample, '"') < 32 ||
      count(src.begin(), src.begin() + sample, '\n') < 16)
    return {};
  unordered_map<string_view, Byte> ids;
  vector<Bytes> columns;
  Bytes dict, shape;
  size_t fields = 0, saved = 0, spaces = 0, literals = 0;
  for (size_t i = 0; i < src.size();) {
    size_t end = find(src.begin() + i, src.end(), '\n') - src.begin();
    size_t start = i;
    while (start < end && src[start] == ' ')
      ++start;
    size_t value = i;
    Byte id = 0;
    if (start + 3 < end && start - i <= 223 && src[start] == '"' &&
        (lower(src[start + 1]) || upper(src[start + 1]) ||
         src[start + 1] == '_')) {
      size_t j = start + 1;
      while (j < end && j - start < 128 && src[j] != '"')
        ++j;
      if (j + 1 < end && src[j] == '"' && src[j + 1] == ':') {
        j += 2;
        while (j < end && src[j] == ' ')
          ++j;
        string_view key(reinterpret_cast<const char *>(src.data() + start),
                        j - start);
        auto it = ids.find(key);
        if (it == ids.end() && ids.size() < 255) {
          id = Byte(ids.size() + 1);
          ids.emplace(key, id);
          columns.emplace_back();
          dict.insert(dict.end(), src.begin() + start, src.begin() + j);
          dict.push_back('\n');
        } else if (it != ids.end())
          id = it->second;
        if (id) {
          ++fields;
          saved += j - i - 2;
          value = j;
        }
      }
    }
    shape.push_back(id);
    if (id)
      shape.push_back(Byte(32 + start - i));
    else {
      spaces += min<size_t>(start - i, 223);
      ++literals;
    }
    Bytes &target = id ? columns[id - 1] : shape;
    target.insert(target.end(), src.begin() + value, src.begin() + end);
    target.push_back('\n');
    i = end + 1;
  }
  if (fields < 4 * ids.size() || saved < dict.size() + src.size() / 8)
    return {};
  // Only add a count byte on literal lines when net savings exceed
  // one eighth of the transformed input. Versions 3 and 4 signal this.
  size_t size = 6 + dict.size() + shape.size();
  for (const auto &col : columns)
    size += col.size();
  bool indent = spaces > literals + size / 8;
  // Group values only for layout-heavy inputs. Otherwise preserve the
  // original neighboring fields, which can share predictive context.
  if (autoPlan && indent)
    groupColumns(columns, dict, shape);
  if (indent) {
    Bytes compact;
    compact.reserve(shape.size() - spaces + literals);
    for (size_t p = 0; p < shape.size();) {
      Byte id = shape[p++];
      compact.push_back(id);
      if (id) {
        compact.push_back(shape[p++]);
      } else {
        size_t start = p;
        while (p - start < 223 && shape[p] == ' ')
          ++p;
        compact.push_back(Byte(32 + p - start));
        do {
          compact.push_back(shape[p++]);
        } while (shape[p - 1] != '\n');
      }
    }
    shape.swap(compact);
  }
  Bytes raw;
  // Reuse the field dictionary's allocation as the assembly buffer.
  raw.swap(dict);
  raw.reserve(size);
  raw.insert(raw.begin(), 6, 0);
  raw[0] = Byte(ids.size());
  raw[1] = Byte(src.back() != '\n');
  for (unsigned i = 0; i < 4; ++i)
    raw[2 + i] = Byte(shape.size() >> (8 * i));

  raw.insert(raw.end(), shape.begin(), shape.end());
  Bytes{}.swap(shape);
  vector<size_t> ends;
  for (auto &col : columns) {
    if (groups > 1)
      ends.push_back(raw.size());
    raw.insert(raw.end(), col.begin(), col.end());
  }
  columns.clear();
  if (raw.size() >= src.size())
    return {};
  // Snap equal-size cuts to column boundaries. Ignore tiny or duplicate
  // partitions, keeping the layout and dictionary together in stream zero.
  if (autoPlan && groups > 1) {
    // Avoid creating tiny models. Outer independent blocks pass groups=1.
    unsigned cores = std::thread::hardware_concurrency();
    groups = min(
        {groups, cores ? cores : 2u, max(1u, unsigned(raw.size() / 98304))});
  }
  groups = min<unsigned>(groups, raw.size() / 65536);
  if (groups > 1) {
    // Layout bytes are reassembled before parsing, so a large layout can
    // span workers without breaking any value column.
    size_t layoutEnd = ends.front();
    vector<size_t> cuts{0};
    for (unsigned i = 1; i < groups; ++i) {
      size_t target = raw.size() * i / groups;
      if (target < layoutEnd && layoutEnd - target >= 32768) {
        cuts.push_back(target);
        continue;
      }
      auto distance = [target](size_t x) {
        return x > target ? x - target : target - x;
      };
      auto nearest =
          min_element(ends.begin(), ends.end(), [&](size_t a, size_t b) {
            return distance(a) < distance(b);
          });
      if (nearest != ends.end() && *nearest >= cuts.back() + 32768 &&
          raw.size() - *nearest >= 32768)
        cuts.push_back(*nearest);
    }
    if (cuts.size() > 1) {
      // Versions 5 and 6 add a shared seed offset to versions 2 and 4.
      Bytes out = {'J', 'R', Byte(share ? (indent ? 6 : 5) : (indent ? 4 : 2))};
      put(out, src.size());
      put(out, check(src));
      out.push_back(Byte(cuts.size()));
      U at = share ? U(1) << 16 : 0;
      if (share)
        put(out, at);
      cuts.push_back(raw.size());
      auto body = recordStreams<false>(raw, cuts, bypass, at);
      out.insert(out.end(), body.begin(), body.end());
      return out;
    }
  }
  Bytes body = encode<Compact>(raw, bypass);
  // Binary literals can trigger the raster detector inside encode().
  if (body[3] == 6)
    return {};
  Bytes out = {'J', 'R', Byte(indent ? 3 : 1)};
  put(out, src.size());
  put(out, check(src));
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

static Bytes unpackRecords(const Bytes &archive) {
  if (archive.size() < 27 || archive[1] != 'R' || get(archive, 3) > (1u << 27))
    throw runtime_error("bad record header");
  Bytes raw;
  bool indent = archive[2] == 3 || archive[2] == 4 || archive[2] == 6;
  bool shared = archive[2] == 5 || archive[2] == 6;
  if (archive[2] == 1 || archive[2] == 3) {
    if (archive[11] != 'S' || (archive[14] != 2 && archive[14] != 3))
      throw runtime_error("bad record stream");
    Bytes body(archive.begin() + 11, archive.end());
    raw = decode<Compact>(body);
  } else if ((archive[2] == 2 || archive[2] == 4 || shared) &&
             archive[11] >= 2 && archive[11] <= 4) {
    size_t p = shared ? 16 : 12, expanded = 0;
    U at = shared ? get(archive, 12) : 0;
    if (shared && at == 0)
      throw runtime_error("bad seed offset");
    vector<size_t> cuts{p};
    for (unsigned i = 0; i < archive[11]; ++i) {
      size_t len = get(archive, p);
      p += 4;
      if (len < 16 || len > archive.size() - p || archive[p] != 'S' ||
          (archive[p + 3] != 2 && archive[p + 3] != 3 && archive[p + 3] != 6))
        throw runtime_error("bad column stream");
      expanded += get(archive, p + 4);
      if (expanded > 2ull * get(archive, 3))
        throw runtime_error("oversize columns");
      p += len;
      cuts.push_back(p);
    }
    if (p != archive.size())
      throw runtime_error("trailing column data");
    raw = recordStreams<true>(archive, cuts, false, at);
  } else
    throw runtime_error("bad record version");
  if (raw.size() < 6 || raw[1] > 1 || raw.size() >= get(archive, 3))
    throw runtime_error("bad record data");
  size_t limit = get(archive, 3) + raw[1], pos = 6;
  array<size_t, 256> key{}, column{}, counts{};
  auto line = [&](size_t &p, size_t stop) {
    size_t start = p;
    while (p < stop && raw[p] != '\n')
      ++p;
    if (p >= stop)
      throw runtime_error("missing newline");
    ++p;
    return start;
  };
  for (unsigned i = 1; i <= raw[0]; ++i)
    key[i] = line(pos, raw.size());
  size_t end = pos + get(raw, 2);
  if (end > raw.size())
    throw runtime_error("bad record layout");
  for (size_t p = pos; p < end;) {
    Byte id = raw[p++];
    if (id > raw[0] || ((id || indent) && (p >= end || raw[p++] < 32)))
      throw runtime_error("bad record field");
    if (!id)
      line(p, end);
    else
      ++counts[id];
  }
  size_t cursor = end;
  for (unsigned i = 1; i <= raw[0]; ++i) {
    column[i] = cursor;
    for (size_t j = 0; j < counts[i]; ++j)
      line(cursor, raw.size());
  }
  if (cursor != raw.size())
    throw runtime_error("extra record data");
  Bytes out;
  out.reserve(limit);
  auto append = [&](size_t &p, bool newline) {
    size_t start = line(p, raw.size()), stop = p - !newline;
    if (stop - start > limit - out.size())
      throw runtime_error("oversize record");
    out.insert(out.end(), raw.begin() + start, raw.begin() + stop);
  };
  while (pos < end) {
    Byte id = raw[pos++];
    if (id || indent) {
      size_t spaces = raw[pos++] - 32;
      if (spaces > limit - out.size())
        throw runtime_error("oversize padding");
      out.insert(out.end(), spaces, ' ');
    }
    if (!id)
      append(pos, true);
    else {
      size_t k = key[id];
      append(k, false);
      append(column[id], true);
    }
  }
  if (out.size() != limit)
    throw runtime_error("bad record length");
  out.resize(get(archive, 3));
  if (check(out) != get(archive, 7))
    throw runtime_error("bad record checksum");
  return out;
}
