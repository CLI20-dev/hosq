#include <benchmark/benchmark.h>
#include <yyjson.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <glaze/glaze.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "projection.hh"
#include "projection_input.hh"

static_assert(YYJSON_VERSION_MAJOR == 0 && YYJSON_VERSION_MINOR == 12 &&
              YYJSON_VERSION_PATCH == 0);
static_assert(glz::version.major == 9 && glz::version.minor == 1 &&
              glz::version.patch == 0);

namespace all_fields {

std::string input = comparison::projection_input();

struct GlazePayload {
  std::string_view name;
  std::uint64_t count{};
  double ratio{};
  bool ok{};
  std::nullptr_t none{};
  std::array<std::uint64_t, 4> values{};
};

struct GlazeRecord {
  std::uint64_t id{};
  GlazePayload payload;
};

}  // namespace all_fields

template <>
struct glz::meta<all_fields::GlazePayload> {
  using T = all_fields::GlazePayload;
  static constexpr auto value =
      object("name", &T::name, "count", &T::count, "ratio", &T::ratio, "ok",
             &T::ok, "none", &T::none, "values", &T::values);
};

template <>
struct glz::meta<all_fields::GlazeRecord> {
  using T = all_fields::GlazeRecord;
  static constexpr auto value = object("id", &T::id, "payload", &T::payload);
};

namespace all_fields {

auto run_glaze() -> std::array<std::uint64_t, 4> {
  std::vector<GlazeRecord> rows;
  constexpr auto options =
      glz::opts{.error_on_unknown_keys = true, .partial_read = false};
  const auto error = glz::read<options>(rows, input);
  if (error || error.count != input.size()) std::abort();

  std::array<std::uint64_t, 4> checksum{};
  for (const auto& row : rows) {
    checksum[0] += row.id + row.payload.count;
    for (const auto value : row.payload.values) checksum[0] += value;
    checksum[1] += std::bit_cast<std::uint64_t>(row.payload.ratio);
    checksum[2] += row.payload.name.size();
    checksum[3] += row.payload.ok;
  }
  return checksum;
}

auto run_hosq() { return project(input); }

auto run_yyjson() -> std::array<std::uint64_t, 4> {
  yyjson_doc* document = yyjson_read(input.data(), input.size(), 0);
  if (document == nullptr) std::abort();
  yyjson_val* root = yyjson_doc_get_root(document);
  if (!yyjson_is_arr(root)) std::abort();

  std::array<std::uint64_t, 4> checksum{};
  std::size_t index, count;
  yyjson_val* row;
  yyjson_arr_foreach(root, index, count, row) {
    if (!yyjson_is_obj(row) || yyjson_obj_size(row) != 2) std::abort();
    yyjson_val* id = yyjson_obj_get(row, "id");
    yyjson_val* payload = yyjson_obj_get(row, "payload");
    yyjson_val* name = yyjson_obj_get(payload, "name");
    yyjson_val* number = yyjson_obj_get(payload, "count");
    yyjson_val* ratio = yyjson_obj_get(payload, "ratio");
    yyjson_val* ok = yyjson_obj_get(payload, "ok");
    yyjson_val* none = yyjson_obj_get(payload, "none");
    yyjson_val* values = yyjson_obj_get(payload, "values");
    if (!yyjson_is_uint(id) || !yyjson_is_obj(payload) ||
        yyjson_obj_size(payload) != 6 || !yyjson_is_str(name) ||
        !yyjson_is_uint(number) || !yyjson_is_real(ratio) ||
        !yyjson_is_bool(ok) || !yyjson_is_null(none) || !yyjson_is_arr(values) ||
        yyjson_arr_size(values) != 4)
      std::abort();

    checksum[0] += yyjson_get_uint(id) + yyjson_get_uint(number);
    for (std::size_t value_index = 0; value_index < 4; ++value_index) {
      yyjson_val* value = yyjson_arr_get(values, value_index);
      if (!yyjson_is_uint(value)) std::abort();
      checksum[0] += yyjson_get_uint(value);
    }
    checksum[1] += std::bit_cast<std::uint64_t>(yyjson_get_real(ratio));
    checksum[2] += yyjson_get_len(name);
    checksum[3] += yyjson_get_bool(ok);
  }
  yyjson_doc_free(document);
  return checksum;
}

using Parser = std::array<std::uint64_t, 4> (*)();

void benchmark_parser(benchmark::State& state, Parser parser) {
  for (auto _ : state) {
    auto checksum = parser();
    benchmark::DoNotOptimize(checksum);
  }
  state.SetBytesProcessed(state.iterations() * input.size());
}

}  // namespace all_fields

int main(int argc, char** argv) {
  using namespace all_fields;
  const auto expected = run_hosq();
  if (run_glaze() != expected || run_yyjson() != expected) {
    std::cerr << "all_fields output mismatch\n";
    return 1;
  }

  benchmark::RegisterBenchmark("HOSQ", benchmark_parser, run_hosq);
  benchmark::RegisterBenchmark("Glaze", benchmark_parser, run_glaze);
  benchmark::RegisterBenchmark("yyjson", benchmark_parser, run_yyjson);
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 2;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
