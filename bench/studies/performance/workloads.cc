#include <benchmark/benchmark.h>

#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>

#include "../comparison/projection.hh"
#include "../comparison/projection_input.hh"

template <class T>
void print_checksum(const T& value) {
  if constexpr (std::is_integral_v<T>)
    std::cout << value;
  else {
    for (auto v : value) std::cout << v << ',';
  }
}

std::uint64_t input_hash(std::string_view s) {
  std::uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

template <class Project>
void add_case(const char* name, const std::string& input, Project project) {
  std::cout << name << " bytes=" << input.size()
            << " fnv1a64=" << input_hash(input) << " checksum=";
  print_checksum(project(input));
  std::cout << "\n";
  benchmark::RegisterBenchmark(name, [&input, project](benchmark::State& state) {
    for (auto _ : state) {
      auto checksum = project(input);
      benchmark::DoNotOptimize(checksum);
    }
    state.SetBytesProcessed(state.iterations() * input.size());
  });
}

int main(int argc, char** argv) {
  bool verify = argc == 2 && std::string_view(argv[1]) == "--verify-only";
  const auto compact = comparison::make_records(2048);
  const auto shuffled = comparison::make_records(2048, true);
  const auto pretty = comparison::make_records(2048, false, true);
  const auto shuffled_pretty = comparison::make_records(2048, true, true);
  // Preserve the names used by the revision report schema.
  add_case("id_only", compact, id_only::project);
  add_case("partial_fields", compact, partial_fields::project);
  add_case("all_fields", compact, all_fields::project);
  add_case("all_fields_randomize", shuffled, all_fields::project);
  add_case("id_only_pretty", pretty, id_only::project);
  add_case("partial_fields_pretty", pretty, partial_fields::project);
  add_case("all_fields_pretty", pretty, all_fields::project);
  add_case("all_fields_randomize_pretty", shuffled_pretty, all_fields::project);
  if (verify) return 0;
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 2;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
