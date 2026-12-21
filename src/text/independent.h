#include "boundaries.h"
// Compatible with storage/blocks.py for up to four independent blocks.
static Bytes independent(Bytes &input, bool dec, bool natural = true) {
  unsigned k =
      dec ? U(input.at(4)) + 1 : min<size_t>(4, input.size() / 1100000);
  if (!dec && k < 2)
    return compressFile(input);
  if (k > 4)
    throw runtime_error("too many independent blocks");
  vector<size_t> cuts;
  if (dec) {
    size_t pos = 5 + 4 * k;
    cuts.push_back(pos);
    for (unsigned i = 0; i < k; i++) {
      pos += get(input, 5 + 4 * i);
      if (pos > input.size())
        throw runtime_error("bad block length");
      cuts.push_back(pos);
    }
    if (pos != input.size())
      throw runtime_error("bad archive length");
  } else {
    if (natural)
      cuts = boundaries::choose(input.data(), input.size(), k);
    cuts.insert(cuts.begin(), 0);
    cuts.push_back(input.size());
    bool valid = cuts.size() == k + 1;
    for (unsigned i = 0; valid && i < k; i++)
      valid = cuts[i + 1] > cuts[i] && cuts[i + 1] - cuts[i] >= 900000 &&
              cuts[i + 1] - cuts[i] <= input.size() * 11 / (10 * k);
    if (!valid) {
      cuts.resize(k + 1);
      for (unsigned i = 0; i <= k; i++)
        cuts[i] = input.size() * i / k;
    }
  }
  vector<Bytes> output(k);
  auto work = [&](U i) {
    Bytes block(input.begin() + cuts[i], input.begin() + cuts[i + 1]);
    output[i] = dec ? decompressFile(block) : compressFile(block);
  };
  vector<future<void>> tasks;
  for (unsigned i = 1; i < k; i++)
    tasks.push_back(async(launch::async, work, i));
  work(0);
  for (auto &task : tasks)
    task.get();
  Bytes out;
  if (!dec) {
    out = {'R', 'B', '0', '1', Byte(k - 1)};
    for (auto &b : output)
      put(out, b.size());
  }
  size_t n = out.size();
  for (auto &b : output)
    n += b.size();
  out.reserve(n);
  for (auto &b : output)
    out.insert(out.end(), b.begin(), b.end());
  return out;
}
