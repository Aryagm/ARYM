#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace boundaries {
// Choose the nearest line break within a bounded window around each cut.
// Disjoint windows keep cuts ordered even for very long lines.
inline std::vector<size_t> choose(const uint8_t *data, size_t size, unsigned blocks) {
  std::vector<size_t> cuts;
  if (blocks < 2 || size < blocks)
    return cuts;
  const size_t radius = size / blocks / 16;
  for (unsigned i = 1; i < blocks; ++i) {
    const size_t target = uint64_t(size) * i / blocks;
    size_t cut = target;
    for (size_t d = 0; d <= radius; ++d) {
      if (data[target - d - 1] == '\n') {
        cut = target - d;
        break;
      }
      if (data[target + d - 1] == '\n') {
        cut = target + d;
        break;
      }
    }
    cuts.push_back(cut);
  }
  return cuts;
}
} // namespace boundaries
