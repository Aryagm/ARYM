// Detect a recurring scanline by sampling non-uniform bytes. Only the
// encoder searches for the lag. Four bytes in the stream tell the decoder.
static U stride(const Bytes &b) {
  if (b.size() < 8192)
    return 0;
  size_t flat = 0;
  for (auto x : b)
    flat += x == 0 || x == 255;
  if (flat < b.size() / 2)
    return 0;
  U maxLag = min<size_t>(4096, b.size() / 16);
  Buffer<U> sample;
  for (U i = maxLag; i < b.size(); i++)
    if (b[i] && b[i] != 255)
      sample.push_back(i);
  if (sample.size() < 128)
    return 0;
  U best = ~0u, width = 0;
  U n = min<size_t>(sample.size(), 1024);
  for (U d = 1; d <= maxLag; d++) {
    U cost = 0;
    for (U k = 0; k < n; k++) {
      auto i = sample[k * L(sample.size()) / n];
      cost += __builtin_popcount(b[i] ^ b[i - d]);
    }
    if (cost < best) {
      best = cost;
      width = d;
    }
  }
  return width > 3 && best < 2 * n ? width : 0;
}

template <bool decode> static void raster(Bytes &pixels, U width, Range &rc) {
  if (width < 4 || width > 4096)
    throw runtime_error("invalid stride");
  constexpr int K = 10;
  Buffer<array<int, K>> mix(1024);
  Buffer<U> bins(1 << 19, 32768);
  for (auto &row : mix)
    row.fill(128);
  U left = 0;
  U flat[2][2] = {{1, 1}, {1, 1}};
  for (int i = 0; i < (int)pixels.size(); i++) {
    auto row = [&](int j) -> U {
      if (j <= 0)
        return 0;
      return (pixels[j - 1] << 16) | (pixels[j] << 8) | pixels[j + 1];
    };
    U a = row(i - width), b = row(i - 2 * width), c = row(i - 3 * width);
    Byte current = 0;
    for (int k = 7; k >= 0; k--) {
      U above = a >> (k + 2), second = b >> (k + 2), third = c >> (k + 2);
      if ((left == 0 && a == 0 && b == 0) ||
          (left == ~0u && a == 0xffffff && b == 0xffffff)) {
        auto &r = flat[left & 1];
        int p = clamp(int((L(r[1]) << 16) / (r[0] + r[1])), 1, 65535);
        int y = rc.bit<decode>((pixels[i] >> k) & 1, p);
        r[y]++;
        left = left * 2 + y;
        current = current * 2 + y;
        continue;
      }
      U ctx[K] = {
          left & 255,
          above & 8191,
          (above & 224) * 8 + (left & 7),
          ((above >> 4 & 31) << 5) | (left & 31),
          ((above >> 3 & 127) << 9) | ((second >> 4 & 31) << 4) | (left & 15),
          ((above >> 2 & 511) << 12) | ((second >> 3 & 127) << 5) | (left & 31),
          ((third >> 4 & 31) << 12) | ((second >> 4 & 31) << 7) |
              ((above >> 4 & 31) << 2) | (left & 3),
          ((above & 4095) << 8) | (left & 255),
          ((above >> 5 & 7) << 3) | (second >> 5 & 7),
          ((above >> 6 & 15) << 8) | ((second >> 6 & 15) << 4) | (left & 15)};
      int x[K], score = 0;
      U *cell[K];
      auto &w =
          mix[((above >> 4 & 31) << 5) | ((left & 7) << 2) | (second >> 6 & 3)];
      for (int j = 0; j < K; j++) {
        cell[j] = &bins[hash32(ctx[j] + j * 0x9e3779b9u) & (bins.size() - 1)];
        x[j] = t.logit[(*cell[j] & 65535) >> 4];
        score += w[j] * x[j];
      }
      int p = t.sigmoid[clamp(2048 + (score >> 12), 0, 4096)];
      int y = rc.bit<decode>((pixels[i] >> k) & 1, p);
      for (int j = 0; j < K; j++) {
        w[j] = clamp(w[j] + (((65536 * y - p) * x[j] + (1 << 20)) >> 21), -8192,
                     8192);
        U v = *cell[j], n = v >> 16;
        int q = v & 65535;
        q += (y * 65535 - q) * 16 / (int(n) * 16 + 18);
        *cell[j] = (min(n + 1, 255u) << 16) | q;
      }
      left = left * 2 + y;
      current = current * 2 + y;
    }
    if constexpr (decode)
      pixels[i] = current;
  }
}
