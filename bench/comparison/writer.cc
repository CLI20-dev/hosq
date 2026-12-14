#include <benchmark/benchmark.h>
#include <yyjson.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/hosq.hh"

// This workload also builds against revisions predating the format directory.
#if __has_include("hosq/format/json/reader.hh")
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#else
#include "hosq/json/reader.hh"
#include "hosq/json/writer.hh"
#endif

static_assert(YYJSON_VERSION_HEX == 0x000C00);

namespace {

// Use the same schema on both sides of a benchmark across API revisions.
namespace t = hosq::types;
#if __has_include("hosq/field.hh")
#if __has_include("hosq/detail/document_storage.hh")
namespace v {

using namespace hosq::types;
using String = t::OwnedString;
template <class E>
using Array = t::Vector<E>;

}  // namespace v
#else
namespace v = t;
#endif
#else
namespace v = t::value;
#endif
template <auto Decode>
using Scalar = hosq::Elem<hosq::scan::scalar | Decode | hosq::store::once,
                          hosq::encode::value>;

struct Row {
  hosq::Entry<hosq::Key<"id">,
              Scalar<hosq::decode::unsigned_integer<std::uint64_t>>>
      id;
  hosq::Entry<hosq::Key<"name">, Scalar<t::detail::string_decoder>> name;
  hosq::Entry<hosq::Key<"score">, Scalar<hosq::decode::floating<double>>> score;
  hosq::Entry<hosq::Key<"ok">, Scalar<hosq::decode::typed_boolean>> ok;
};

using Records = hosq::Elem<
    hosq::scan::array |
        hosq::decode::collect<hosq::scan::object | hosq::decode::to<Row>> |
        hosq::store::assign,
    hosq::encode::value>;

enum class Names { plain, escaped, mixed };

auto make_input(std::size_t rows, Names names) -> std::string {
  std::mt19937_64 rng{740};
  std::mt19937_64 mix{742};
  std::string input = "[";
  for (std::size_t i = 0; i < rows; ++i) {
    if (i) input += ',';
    input += R"({"id":)" + std::to_string(rng());
    input += R"(,"name":"record-)" + std::to_string(rng());
    if (names == Names::escaped || (names == Names::mixed && (mix() & 1)))
      input += R"(\n日本語\t\"\\)";
    input += R"(","score":)" + std::to_string(i) + ".5";
    input += (i % 2) ? R"(,"ok":false})" : R"(,"ok":true})";
  }
  return input + ']';
}

auto make_uint_array() -> std::string {
  std::mt19937_64 rng{740};
  std::string input = "[";
  for (unsigned i = 0; i < 2048; ++i) {
    if (i) input += ',';
    input += std::to_string(rng() >> (i % 64));
  }
  return input + ']';
}

auto make_real_array(bool whole) -> std::string {
  std::mt19937_64 rng{741};
  std::string input = "[";
  for (unsigned i = 0; i < 2048; ++i) {
    if (i) input += ',';
    if (i % 2) input += '-';
    input += std::to_string(whole ? (rng() % 1000000) * 10 + 1 : rng() % 10000);
    input += '.';
    // Keep six fractional digits and a nonzero last digit for a canonical
    // fixture.
    input += whole ? "0" : std::to_string(100001 + 10 * (rng() % 90000));
  }
  return input + ']';
}

template <class Document>
auto encode_document(const Document& records) -> std::string {
  std::string output;
  hosq::json::CompactWriter writer{output};
  hosq::Encoder<decltype(writer)> encoder(writer);
  if (!encoder.encode(records)) std::abort();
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

template <class Document>
auto register_case(std::string_view label, const std::string& input) -> bool {
  auto records = std::make_shared<Document>();
  if (hosq::decode_document_into<hosq::json::FastReader<>>(*records, input))
    return false;
  std::shared_ptr<yyjson_doc> doc(yyjson_read(input.data(), input.size(), 0),
                                  yyjson_doc_free);
  if (!doc) return false;
  std::size_t size;
  std::unique_ptr<char, decltype(&std::free)> expected(
      yyjson_write(doc.get(), 0, &size), std::free);
  if (!expected || std::string_view(expected.get(), size) != input ||
      encode_document(*records) != input)
    return false;
  const std::string prefix = "encode/" + std::string(label);
  benchmark::RegisterBenchmark(
      (prefix + "/CompactWriter").c_str(),
      [records, size](benchmark::State& state) {
        measure_output(state, size, [&] { return encode_document(*records); });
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
  using UIntArray = v::Array<v::Uint64>;
  using RealArray = v::Array<v::Float64>;
  if (!register_case<Records>("single", make_input(1, Names::plain)) ||
      !register_case<Records>("records", make_input(2048, Names::plain)) ||
      !register_case<Records>("escaped_records",
                              make_input(2048, Names::escaped)) ||
      !register_case<Records>("mixed_records", make_input(2048, Names::mixed)) ||
      !register_case<UIntArray>("uint_array", make_uint_array()) ||
      !register_case<RealArray>("whole_reals", make_real_array(true)) ||
      !register_case<RealArray>("decimal_reals", make_real_array(false)) ||
      !register_case<v::String>(
          "long_text", R"("head\n)" + std::string(16384, 'x') + R"(日本語")")) {
    std::cerr << "JSON writer outputs differ from fixture\n";
    return 1;
  }
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 2;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
