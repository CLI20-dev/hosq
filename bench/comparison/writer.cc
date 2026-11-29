#include <benchmark/benchmark.h>
#include <yyjson.h>

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/fast_reader.hh"

static_assert(YYJSON_VERSION_HEX == 0x000C00);

namespace {
struct Row {
  hosq::types::Uint64<"id"> id;
  hosq::types::String<"name"> name;
  hosq::types::Float64<"score"> score;
  hosq::types::Bool<"ok"> ok;
};

using Records = hosq::Elem<
    hosq::scan::array |
        hosq::decode::collect<hosq::scan::object | hosq::decode::to<Row>> |
        hosq::store::assign,
    hosq::encode::value>;

auto make_input(std::size_t rows, bool escaped) -> std::string {
  std::mt19937_64 rng{740};
  std::string input = "[";
  for (std::size_t i = 0; i < rows; ++i) {
    if (i) input += ',';
    input += R"({"id":)" + std::to_string(rng());
    input += R"(,"name":"record-)" + std::to_string(rng());
    if (escaped) input += R"(\n日本語\t\"\\)";
    input += R"(","score":)" + std::to_string(i) + ".5";
    input += (i % 2) ? R"(,"ok":false})" : R"(,"ok":true})";
  }
  return input + ']';
}

auto encode_records(const Records& records) -> std::string {
  std::string output;
  hosq::json::CompactWriter writer{output};
  if (!hosq::encode_into(records, writer)) std::abort();
  return output;
}

// Amortize timer transitions and keep each buffer alive until timing stops.
template <class Encode>
auto measure_output(benchmark::State& state, std::size_t size, Encode encode)
    -> void {
  constexpr std::size_t batch_size = 16;
  std::vector<decltype(encode())> buffers;
  buffers.reserve(batch_size);
  while (state.KeepRunningBatch(batch_size)) {
    for (std::size_t i = 0; i < batch_size; ++i) buffers.push_back(encode());
    benchmark::DoNotOptimize(buffers.data());
    benchmark::ClobberMemory();
    state.PauseTiming();
    buffers.clear();
    state.ResumeTiming();
  }
  state.SetBytesProcessed(state.iterations() * size);
}

auto register_case(std::string_view label, std::size_t rows, bool escaped)
    -> bool {
  const auto input = make_input(rows, escaped);
  auto records = std::make_shared<Records>();
  if (hosq::decode_document_into<hosq::json::FastReader<>>(*records, input))
    return false;
  std::shared_ptr<yyjson_doc> doc(yyjson_read(input.data(), input.size(), 0),
                                  yyjson_doc_free);
  if (!doc) return false;
  std::size_t size;
  std::unique_ptr<char, decltype(&std::free)> expected(
      yyjson_write(doc.get(), 0, &size), std::free);
  if (!expected || std::string_view(expected.get(), size) != input ||
      encode_records(*records) != input)
    return false;
  const std::string prefix = "encode/" + std::string(label);
  benchmark::RegisterBenchmark(
      (prefix + "/CompactWriter").c_str(),
      [records, size](benchmark::State& state) {
        measure_output(state, size, [&] { return encode_records(*records); });
      });
  benchmark::RegisterBenchmark(
      (prefix + "/yyjson").c_str(), [doc, size](benchmark::State& state) {
        measure_output(state, size, [&] {
          auto* output = yyjson_write(doc.get(), 0, nullptr);
          if (!output) std::abort();
          return std::unique_ptr<char, decltype(&std::free)>(output, std::free);
        });
      });
  return true;
}
}  // namespace

auto main(int argc, char** argv) -> int {
  if (!register_case("single", 1, false) ||
      !register_case("records", 2048, false) ||
      !register_case("escaped_records", 2048, true)) {
    std::cerr << "JSON writer outputs differ from fixture\n";
    return 1;
  }
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 2;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
