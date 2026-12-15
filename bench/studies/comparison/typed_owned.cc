#include <benchmark/benchmark.h>
#include <yyjson.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "compact_input.hh"
#include "hosq/document.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

static_assert(YYJSON_VERSION_MAJOR == 0 && YYJSON_VERSION_MINOR == 12 &&
              YYJSON_VERSION_PATCH == 0);

namespace typed_owned {

const std::string input = comparison::make_compact_input(2048);

struct HighPayload {
  hosq::Field<"name", hosq::types::String> name;
  hosq::Field<"count", hosq::types::Uint64> count;
  hosq::Field<"ratio", hosq::types::Float64> ratio;
  hosq::Field<"ok", hosq::types::Bool> ok;
  hosq::Field<"none", hosq::types::Null> none;
  hosq::Field<"values", hosq::types::Array<hosq::types::Uint64>> values;
};

using HighPayloadElem =
    hosq::Elem<hosq::scan::object | hosq::decode::to<HighPayload> |
                   hosq::store::assign,
               hosq::encode::value>;

struct HighRecord {
  hosq::Field<"id", hosq::types::Uint64> id;
  hosq::Entry<hosq::Key<"payload">, HighPayloadElem> payload;
};

using HighRecordElem =
    hosq::Elem<hosq::scan::object | hosq::decode::to<HighRecord> |
                   hosq::store::assign,
               hosq::encode::value>;

using HighRoot = hosq::types::Array<HighRecordElem>;

auto checksum_root(const HighRoot& root) -> std::array<std::uint64_t, 4> {
  std::array<std::uint64_t, 4> checksum{};
  for (const auto& row : root.value()) {
    const auto& payload = *row.payload;
    checksum[0] += *row.id + *payload.count;
    for (const auto value : *payload.values) checksum[0] += value;
    checksum[1] += std::bit_cast<std::uint64_t>(*payload.ratio);
    checksum[2] += (*payload.name).size();
    checksum[3] += *payload.ok;
  }
  return checksum;
}

auto run_hosq() -> std::array<std::uint64_t, 4> {
  hosq::Document<HighRoot> root;
  root.assign(input);
  const auto result = hosq::parse<hosq::json::Reader<>>(root);
  if (!result.is_ok()) std::abort();
  return checksum_root(*root);
}

auto run_yyjson() -> std::array<std::uint64_t, 4> {
  yyjson_doc* document = yyjson_read(input.data(), input.size(), 0);
  if (document == nullptr) std::abort();
  yyjson_val* arr = yyjson_doc_get_root(document);
  if (!yyjson_is_arr(arr)) std::abort();

  HighRoot root;
  // Keep the DOM and decoded arrays alive until the same typed traversal
  // has consumed all views.
  std::vector<HighRecord> out;
  std::vector<std::vector<std::uint64_t>> arrays;
  arrays.reserve(yyjson_arr_size(arr));
  out.reserve(yyjson_arr_size(arr));

  std::size_t index, count;
  yyjson_val* row;
  yyjson_arr_foreach(arr, index, count, row) {
    if (!yyjson_is_obj(row) || yyjson_obj_size(row) != 2) std::abort();
    yyjson_val* id = yyjson_obj_get(row, "id");
    yyjson_val* pl = yyjson_obj_get(row, "payload");
    if (!yyjson_is_uint(id) || !yyjson_is_obj(pl) || yyjson_obj_size(pl) != 6)
      std::abort();
    yyjson_val* name = yyjson_obj_get(pl, "name");
    yyjson_val* number = yyjson_obj_get(pl, "count");
    yyjson_val* ratio = yyjson_obj_get(pl, "ratio");
    yyjson_val* ok = yyjson_obj_get(pl, "ok");
    yyjson_val* none = yyjson_obj_get(pl, "none");
    yyjson_val* values = yyjson_obj_get(pl, "values");
    if (!yyjson_is_str(name) || !yyjson_is_uint(number) ||
        !yyjson_is_real(ratio) || !yyjson_is_bool(ok) || !yyjson_is_null(none) ||
        !yyjson_is_arr(values))
      std::abort();

    auto& rec = out.emplace_back();
    *rec.id = yyjson_get_uint(id);
    HighPayload& hp = *rec.payload;
    *hp.name = {yyjson_get_str(name), yyjson_get_len(name)};
    *hp.count = yyjson_get_uint(number);
    *hp.ratio = yyjson_get_real(ratio);
    *hp.ok = yyjson_get_bool(ok);
    *hp.none = nullptr;
    auto& dst_values = arrays.emplace_back();
    dst_values.reserve(yyjson_arr_size(values));
    std::size_t vi, vn;
    yyjson_val* elem;
    yyjson_arr_foreach(values, vi, vn, elem) {
      if (!yyjson_is_uint(elem)) std::abort();
      dst_values.push_back(yyjson_get_uint(elem));
    }
    *hp.values = dst_values;
  }
  root.value() = out;
  const auto checksum = checksum_root(root);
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

}  // namespace typed_owned

int main(int argc, char** argv) {
  using namespace typed_owned;
  if (run_hosq() != run_yyjson()) {
    std::cerr << "Checksum mismatch between HOSQ and yyjson\n";
    return 1;
  }

  benchmark::RegisterBenchmark("HOSQ", &benchmark_parser, &run_hosq);
  benchmark::RegisterBenchmark("yyjson", &benchmark_parser, &run_yyjson);

  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 1;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
  return 0;
}
