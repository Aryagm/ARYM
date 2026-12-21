// Predict isolated line breaks among spaces, preserving all other whitespace.
template <bool decode>
static void wrapWalk(Bytes &text, Range &rc, unsigned width) {
  array<array<U, 2>, 4096> count;
  for (auto &row : count)
    row = {2, 1};
  unsigned col = 0;
  auto ws = [](Byte x) { return x <= 32; };
  for (size_t i = 0; i < text.size(); i++) {
    auto x = text[i];
    if ((x == 32 || x == 10) && i > 0 && i + 1 < text.size() &&
        !ws(text[i - 1]) && !ws(text[i + 1]) && text[i + 1] != '.' &&
        text[i + 1] != '<') {
      size_t j = i + 1;
      while (j < text.size() && !ws(text[j]))
        j++;
      unsigned next = col + j - i;
      int prior = text[i - 1];
      int pc = prior == '.' || prior == '?' || prior == '!' || prior == '"' ||
               prior == '>';
      int gap = clamp(int(next) - int(width) + 9, 0, 17);
      int key = gap * 128 + min(col / 4, 31u) * 4 + pc * 2 + upper(text[i + 1]);
      auto &row = count[key];
      int bit = rc.bit<decode>(x == 10, prob(row));
      bump(row, bit);
      if constexpr (decode)
        text[i] = bit ? 10 : 32;
      else
        text[i] = 32;
      x = bit ? 10 : 32;
    }
    col = x == 10 ? 0 : col + 1;
  }
}
static Bytes wrapEncode(Bytes &data, U &originalCrc) {
  if (data.size() < 100000 ||
      count(data.begin(), data.end(), 0) > data.size() / 100 ||
      find(data.begin(), data.end(), 13) != data.end())
    return {};
  unsigned hist[128] = {};
  size_t lines = 0, col = 0;
  for (auto x : data) {
    if (x == 10) {
      if (col < 128)
        hist[col]++;
      lines++;
      col = 0;
    } else
      col++;
  }
  unsigned best = 0, w = 0;
  for (int i = 40; i < 120; i++) {
    unsigned n = 0;
    for (int j = -3; j <= 3; j++)
      n += hist[i + j];
    if (n > best) {
      best = n;
      w = i;
    }
  }
  if (best < 200 || best * 8 < lines || hist[0] * 12 > lines)
    return {};
  // Only wrapped inputs need a second checksum for the original bytes.
  originalCrc = check(data);
  Bytes out{Byte(w + 3)};
  Range rc{0, ~0u, 0, 0, out};
  wrapWalk<false>(data, rc, w + 3);
  for (int i = 3; i >= 0; --i)
    out.push_back(rc.lo >> (8 * i));
  return out;
}
static void wrapDecode(Bytes &data, Bytes &side) {
  Range rc{0, ~0u, 0, 1, side};
  for (int i = 0; i < 4; i++)
    rc.x = rc.x * 256 + rc.read();
  wrapWalk<true>(data, rc, side[0]);
  if (rc.pos != side.size())
    throw runtime_error("invalid wrap");
}
