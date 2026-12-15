// clang++ -O3 -march=native -std=c++20 -Iinclude
// bench/json/diagnostics/number_array.cc
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <hosq/format/json/reader.hh>
#include <hosq/hosq.hh>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

using namespace hosq;

template <class T>
void run(const char* name, int low, int hi) {
  using Array = types::Array<std::conditional_t<std::is_floating_point_v<T>,
                                                types::Float64, types::Uint64>>;
  std::string data = "[";
  std::mt19937 rng(42);
  for (int n = 0; n < 16384; ++n) {
    if (n) data += ',';
    if constexpr (std::is_same_v<T, double>) data += "12.";
    int count = low + rng() % (hi - low + 1);
    data += char('1' + rng() % 9);
    while (--count) data += char('0' + rng() % 10);
  }
  data += ']';
  using clock = std::chrono::steady_clock;
  double t[7];
  for (auto& time : t) {
    auto start = clock::now();
    for (int rep = 0; rep < 64; rep++) {
      Document<Array> arr;
      arr.assign(data);
      if (!parse<json::Reader<>>(arr).is_ok() || arr->value().size() != 16384)
        std::abort();
      volatile T v = arr->value()[rep];
      (void)v;
    }
    time =
        std::chrono::duration<double, std::nano>(clock::now() - start).count() /
        (64 * 16384);
  }
  std::sort(t, t + 7);
  std::printf("%s %d-%d %.2f ns/value\n", name, low, hi, t[3]);
}

int main() {
  for (auto [lo, hi] : {std::pair{1, 3}, {6, 6}, {1, 9}, {10, 16}, {16, 16}}) {
    run<double>("f64", lo, hi);
    run<std::uint64_t>("u64", lo, hi);
  }
}
