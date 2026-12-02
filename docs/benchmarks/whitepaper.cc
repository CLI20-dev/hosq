/*
 * Experiments for docs/whitepaper.typ. Run from the repository root with
 * Google Benchmark on the compiler's include and library search paths.
 *
 *   c++ -std=c++20 -O3 -DNDEBUG -DHOSQ_USE_FAST_FLOAT=1 -Iinclude \
 *     docs/benchmarks/whitepaper.cc -lbenchmark -pthread -o /tmp/hosq-paper
 *   /tmp/hosq-paper --benchmark_repetitions=7 --benchmark_min_time=0.1s \
 *     --benchmark_enable_random_interleaving=true
 *
 * For the generic writer control, rebuild with -DHOSQ_PAPER_GENERIC_ENCODER
 * and add --benchmark_filter=Write to the run command.
 */
#include <benchmark/benchmark.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <hosq/bson/reader.hh>
#include <hosq/bson/writer.hh>
#include <hosq/hosq.hh>
#include <hosq/json/compact_writer.hh>
#include <hosq/json/fast_reader.hh>
#include <hosq/json/simple_reader.hh>
#include <hosq/msgpack/reader.hh>
#include <hosq/msgpack/writer.hh>
#include <hosq/toml/reader.hh>
#include <hosq/toml/writer.hh>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef HOSQ_PAPER_GENERIC_ENCODER
template <>
struct hosq::ext::EncodePipeline<
    hosq::json::CompactWriter<>,
    std::remove_cv_t<decltype(hosq::encode::value)>> {};
#endif

namespace {
using namespace hosq;
namespace t = hosq::types;
namespace v = hosq::types::value;

struct Sample {
  t::Int64<"id"> id;
  t::String<"name"> name;
  t::Array<"values", v::Int64> values;
};

auto make_sample() -> Sample {
  Sample sample;
  *sample.id = 42;
  *sample.name = "detector";
  auto& values = sample.values->emplace(128);
  std::iota(values.begin(), values.end(), 0);
  return sample;
}

template <class Writer, class Schema>
auto wire(const Schema& value) -> std::string {
  std::string bytes;
  Writer writer{bytes};
  if (!encode_into(value, writer)) std::abort();
  return bytes;
}

template <class Reader, class Writer>
void Decode(benchmark::State& state) {
  const Sample expected = make_sample();
  const auto input = wire<Writer>(expected);
  Sample check;
  if (decode_document_into<Reader>(check, input) || *check.id != *expected.id ||
      *check.name != *expected.name || *check.values != *expected.values)
    std::abort();
  for (auto _ : state) {
    Sample result;
    if (decode_document_into<Reader>(result, input)) std::abort();
    benchmark::DoNotOptimize(result);
  }
  state.SetBytesProcessed(state.iterations() * input.size());
  state.counters["bytes/doc"] = static_cast<double>(input.size());
}

BENCHMARK(Decode<json::FastReader<>, json::CompactWriter<>>)
    ->Name("Decode/JSON");
BENCHMARK(Decode<bson::Reader<>, bson::Writer<>>)->Name("Decode/BSON");
BENCHMARK(Decode<msgpack::Reader<>, msgpack::Writer<>>)
    ->Name("Decode/MessagePack");
BENCHMARK(Decode<toml::Reader<>, toml::Writer<>>)->Name("Decode/TOML");

using Numbers =
    Elem<scan::array | decode::collect<scan::scalar | decode::integer<int>> |
             store::assign,
         encode::value>;

void Write(benchmark::State& state) {
  Numbers numbers;
  numbers->resize(2048);
  std::iota(numbers->begin(), numbers->end(), 0);
  std::string expected = "[";
  for (int i : *numbers) {
    if (i) expected += ',';
    expected += std::to_string(i);
  }
  expected += ']';
  if (wire<json::CompactWriter<>>(numbers) != expected) std::abort();
  for (auto _ : state) {
    auto output = wire<json::CompactWriter<>>(numbers);
    benchmark::DoNotOptimize(output);
  }
}
BENCHMARK(Write);

// Hold the predicate's result fixed and vary only its context requirement.
struct RejectConst {
  auto operator()(const auto&) const -> bool { return false; }
};
struct RejectMutable {
  template <class C>
    requires(!std::is_const_v<C>)
  auto operator()(C&) const -> bool {
    return false;
  }
};
template <auto Predicate>
using Probe = Try<Elem<match::predicate<Predicate>, noop_encoder>>;

struct CountingReader : json::SimpleReader {
  struct state_type : SimpleReader::state_type {
    mutable int saves = 0;
    int restores = 0;
    auto checkpoint() const -> Checkpoint {
      ++saves;
      return SimpleReader::state_type::checkpoint();
    }
    void rollback(Checkpoint checkpoint) {
      ++restores;
      SimpleReader::state_type::rollback(std::move(checkpoint));
    }
  };
};

template <auto Reject>
void Checkpoints(benchmark::State& state) {
  struct Choices {
    Probe<Reject> reject;
    Probe<[](const auto&) { return true; }> accept;
  } choices;
  CountingReader reader;
  CountingReader::state_type cursor;
  constexpr std::string_view input = "[0,1,2,3,4,5,6,7]";
  for (auto _ : state) {
    reader.reset(cursor, input);
    cursor.saves = cursor.restores = 0;
    if (!reader.next_token(cursor) ||
        !Decoder<CountingReader>::decode_nested(choices, reader, cursor).is_ok())
      std::abort();
    benchmark::DoNotOptimize(cursor);
  }
  state.counters["saves"] = cursor.saves;
  state.counters["restores"] = cursor.restores;
}
BENCHMARK(Checkpoints<RejectConst{}>)->Name("Checkpoints/const");
BENCHMARK(Checkpoints<RejectMutable{}>)->Name("Checkpoints/mutable");

template <StringLiteral Key>
auto count_key(std::size_t& checksum, std::size_t id) {
  return meta::make_handler<Key>([&checksum, id] { checksum += id; });
}

template <bool Trie>
void Lookup(benchmark::State& state) {
  std::size_t checksum = 0;
  auto handlers = std::tuple{
      count_key<"user_id">(checksum, 1),   count_key<"user_name">(checksum, 2),
      count_key<"user_role">(checksum, 3), count_key<"user_state">(checksum, 4),
      count_key<"count">(checksum, 5),     count_key<"region">(checksum, 6),
      count_key<"ratio">(checksum, 7),     count_key<"enabled">(checksum, 8)};
  std::array<std::string_view, 10> keys{
      "user_id", "user_name", "user_role", "user_state", "count",
      "region",  "ratio",     "enabled",   "user_age",   "x"};
  std::mt19937 generator(42);
  std::shuffle(keys.begin(), keys.end(), generator);
  for (auto _ : state) {
    checksum = 0;
    benchmark::ClobberMemory();
    for (auto key : keys) {
      benchmark::DoNotOptimize(key);
      if constexpr (Trie) {
        meta::match(key, handlers);
      } else {
        std::apply(
            [key](auto&... entry) {
              (void)((key == entry.view() && (entry(), true)) || ...);
            },
            handlers);
      }
    }
    benchmark::DoNotOptimize(checksum);
    if (checksum != 36) std::abort();
  }
}
BENCHMARK(Lookup<true>)->Name("Lookup/trie");
BENCHMARK(Lookup<false>)->Name("Lookup/linear");
}  // namespace

BENCHMARK_MAIN();
