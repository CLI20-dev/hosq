// clang++ -O3 -std=c++20 -Iinclude bench/json/diagnostics/number_parse.cc -o
// /tmp/number_parse
#include <hosq/third_party/fast_float/fast_float.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

template <class T>
void measure(const char* name, int low, int high, bool exact) {
  std::mt19937 rng(42);
  std::string data;
  std::vector<size_t> offsets;
  for (int n = 0; n < 16384; ++n) {
    offsets.push_back(data.size());
    if constexpr (std::is_same_v<T, double>) data += "12.";
    int count = low + rng() % (high - low + 1);
    data += char('1' + rng() % 9);
    while (--count) data += char('0' + rng() % 10);
    data += ',';
  }
  offsets.push_back(data.size());
  using clock = std::chrono::steady_clock;
  double times[7];
  for (double& time : times) {
    T sum{};
    auto start = clock::now();
    for (int rep = 0; rep < 64; ++rep) {
      for (size_t j = 1; j < offsets.size(); ++j) {
        auto first = data.data() + offsets[j - 1];
        auto end = data.data() + (exact ? offsets[j] - 1 : data.size());
        T value{};
        auto r = fast_float::from_chars(first, end, value);
        if (r.ec != std::errc{} || r.ptr != data.data() + offsets[j] - 1)
          std::abort();
        sum += value;
      }
    }
    time =
        std::chrono::duration<double, std::nano>(clock::now() - start).count() /
        (64 * (offsets.size() - 1));
    volatile T sink = sum;
    (void)sink;
  }
  std::sort(times, times + 7);
  std::printf("%s %2d-%2d %s %.2f ns/value\n", name, low, high,
              exact ? "exact" : "prefix", times[3]);
}

int main() {
  for (bool exact : {false, true}) {
    for (auto [lo, hi] : {std::pair{1, 3}, {6, 6}, {1, 9}, {10, 16}, {16, 16}}) {
      measure<double>("f64", lo, hi, exact);
      measure<uint64_t>("u64", lo, hi, exact);
    }
  }
}
