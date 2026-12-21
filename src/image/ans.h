// One normalized residual histogram per activity level. A plane is encoded
// backwards so the decoder can reconstruct contexts in raster order.
struct ANS {
  static constexpr U scale = 14, total = 1 << scale, base = 1 << 23;
  struct Interval {
    U start, freq;
  };
  Interval table[24][256]{};
  vector<Byte> lookup;
  vector<uint16_t> tokens;
  Bytes &buf;
  U state = base;
  size_t pos = 0;
  U read() { return buf.at(pos++); }
  ANS(Bytes &b, bool decode, int n) : buf(b) {
    if (!decode) {
      buf.reserve(n);
      tokens.reserve(n);
      return;
    }
    lookup.resize(24 * total);
    for (U c = 0; c < 24; c++) {
      U sum = 0;
      while (sum < total) {
        U i = read(), f = read();
        if (f >= 128)
          f = (f - 128) + (read() << 7);
        if (!f || sum + f > total || table[c][i].freq)
          throw runtime_error("bad frequency");
        table[c][i] = {sum, f};
        fill_n(lookup.data() + c * total + sum, f, i);
        sum += f;
      }
    }
    state = get(buf, pos);
    pos += 4;
  }
  void add(int c, int s) {
    tokens.push_back(c * 256 + s);
    table[c][s].freq++;
  }
  int next(int c) {
    U slot = state & (total - 1), s = lookup[c * total + slot];
    auto t = table[c][s];
    state = t.freq * (state >> scale) + slot - t.start;
    while (state < base)
      state = state * 256 + read();
    return s;
  }
  void finish() {
    for (auto &row : table) {
      U sum = 0, n = 0;
      for (auto t : row) {
        sum += t.freq;
        n += t.freq != 0;
      }
      if (!n) {
        row[0].freq = sum = n = 1;
      }
      U start = 0;
      for (int i = 0; i < 256; i++)
        if (row[i].freq) {
          // Allocate at least one slot to each remaining symbol.
          U f = 1 + U(L(row[i].freq) * (total - n) / sum);
          row[i] = {start, f};
          start += f;
        }
      auto best = max_element(begin(row), end(row),
                              [](auto a, auto b) { return a.freq < b.freq; });
      best->freq += total - start;
      start = 0;
      for (int i = 0; i < 256; i++)
        if (U f = row[i].freq) {
          row[i].start = start;
          start += f;
          buf.push_back(i);
          if (f < 128)
            buf.push_back(f);
          else {
            buf.push_back(128 + (f & 127));
            buf.push_back(f >> 7);
          }
        }
    }
    size_t offset = buf.size();
    put(buf, 0);
    for (auto it = tokens.rbegin(); it != tokens.rend(); ++it) {
      auto t = table[*it >> 8][*it & 255];
      while (state >= ((base >> scale) << 8) * t.freq) {
        buf.push_back(state);
        state >>= 8;
      }
      state = ((state / t.freq) << scale) + state % t.freq + t.start;
    }
    for (int i = 0; i < 4; i++)
      buf[offset + i] = state >> (i * 8);
    reverse(buf.begin() + offset + 4, buf.end());
  }
};
