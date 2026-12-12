#include "hosq/dom.hh"

#include <benchmark/benchmark.h>
#include <yyjson.h>

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "compact_input.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"
#include "hosq/types.hh"

static_assert(YYJSON_VERSION_HEX == 0x000C00);

namespace {

constexpr std::size_t rows = 2048;
const auto input = comparison::make_compact_input(rows);

auto count_pointer(std::size_t row) -> std::string {
  return "/" + std::to_string(row) + "/payload/count";
}

const auto queries = [] {
  std::array<std::string, 32> result;
  std::mt19937_64 generator{740};
  for (auto& query : result) query = count_pointer(generator() % rows);
  return result;
}();

struct HosqDom {
  hosq::Dom<> dom;

  HosqDom() {
    hosq::Elem<hosq::decode::dom | hosq::store::assign, hosq::encode::dom> elem;
    if (hosq::decode_document_into<hosq::json::FastReader<>>(elem, input))
      std::abort();
    dom = std::move(elem.value());
  }

  auto lookup(std::string_view path) const -> hosq::DomView {
    // Queries have the form /<row>/payload/count.
    const char* end = path.data() + path.size();
    std::size_t row{};
    const auto [suffix, ec] = std::from_chars(path.data() + 1, end, row);
    if (ec != std::errc{} || suffix == end || *suffix != '/') return {};
    return dom[row]["payload"]["count"];
  }

  auto contains(std::string_view path) const -> bool {
    return static_cast<bool>(lookup(path));
  }

  auto read_count(std::string_view path) const -> std::uint64_t {
    const auto v = lookup(path).as<std::uint64_t>();
    if (!v) std::abort();
    return *v;
  }
};

auto checked_uint(yyjson_val* value) -> std::uint64_t {
  if (!yyjson_is_uint(value)) std::abort();
  return yyjson_get_uint(value);
}

struct YyDom {
  std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc{
      yyjson_read(input.data(), input.size(), 0), yyjson_doc_free};

  YyDom() {
    if (!doc) std::abort();
  }

  auto lookup(std::string_view path) const -> yyjson_val* {
    return yyjson_ptr_getn(yyjson_doc_get_root(doc.get()), path.data(),
                           path.size());
  }

  auto contains(std::string_view path) const -> bool {
    return lookup(path) != nullptr;
  }

  auto read_count(std::string_view path) const -> std::uint64_t {
    return checked_uint(lookup(path));
  }
};

// An application can index just the top-level array for repeated random access.
struct YyIndexedRows : YyDom {
  std::vector<yyjson_val*> row_nodes;

  YyIndexedRows() {
    auto* root = yyjson_doc_get_root(doc.get());
    row_nodes.reserve(yyjson_arr_size(root));
    std::size_t index, size;
    yyjson_val* row;
    yyjson_arr_foreach(root, index, size, row) { row_nodes.push_back(row); }
  }

  auto read_count(std::string_view path) const -> std::uint64_t {
    // All benchmark queries have the form /<row>/<member path>.
    const char* end = path.data() + path.size();
    std::size_t row;
    const auto [suffix, ec] = std::from_chars(path.data() + 1, end, row);
    if (ec != std::errc{} || suffix == end || *suffix != '/' ||
        row >= row_nodes.size())
      std::abort();
    return checked_uint(yyjson_ptr_getn(row_nodes[row], suffix, end - suffix));
  }
};

using UnifiedDom = HosqDom;

template <class Dom>
auto sum_counts(const Dom& dom) -> std::uint64_t {
  std::uint64_t sum = 0;
  for (const auto& path : queries) sum += dom.read_count(path);
  return sum;
}

auto verify() -> bool {
  UnifiedDom unified;
  YyDom yy;
  YyIndexedRows indexed_yy;
  for (std::size_t row = 0; row < rows; ++row) {
    const auto path = count_pointer(row);
    auto* value = yy.lookup(path);
    if (!yyjson_is_uint(value)) return false;
    if (unified.read_count(path) != yyjson_get_uint(value) ||
        indexed_yy.read_count(path) != yyjson_get_uint(value))
      return false;
  }
  const auto expected_sum = sum_counts(yy);
  if (sum_counts(unified) != expected_sum ||
      sum_counts(indexed_yy) != expected_sum)
    return false;
  auto missing = count_pointer(rows);
  return !unified.contains(missing) && !yy.contains(missing);
}

template <class Dom>
auto register_processing(const std::string& name) -> void {
  benchmark::RegisterBenchmark(("process/sum_32/" + name).c_str(),
                               [](benchmark::State& state) {
                                 Dom dom;
                                 for (auto _ : state) {
                                   auto sum = sum_counts(dom);
                                   benchmark::DoNotOptimize(sum);
                                 }
                               });
  benchmark::RegisterBenchmark(("input_to_sum_32/" + name).c_str(),
                               [](benchmark::State& state) {
                                 for (auto _ : state) {
                                   {
                                     Dom dom;
                                     auto sum = sum_counts(dom);
                                     benchmark::DoNotOptimize(sum);
                                     state.PauseTiming();
                                   }
                                   state.ResumeTiming();
                                 }
                               });
}

template <class Dom>
auto register_cases(const std::string& name) -> void {
  register_processing<Dom>(name);
  benchmark::RegisterBenchmark(
      ("build/" + name).c_str(), [](benchmark::State& state) {
        for (auto _ : state) {
          Dom dom;
          benchmark::DoNotOptimize(dom);
        }
        state.SetBytesProcessed(state.iterations() * input.size());
      });
  for (const auto row : {std::size_t{0}, rows - 1}) {
    const auto label =
        std::string(row == 0 ? "lookup/first/" : "lookup/last/") + name;
    benchmark::RegisterBenchmark(label.c_str(), [row](benchmark::State& state) {
      Dom dom;
      const auto path = count_pointer(row);
      for (auto _ : state) {
        auto found = dom.contains(path);
        benchmark::DoNotOptimize(found);
      }
    });
  }
  benchmark::RegisterBenchmark(
      ("lookup/dispersed_32/" + name).c_str(), [](benchmark::State& state) {
        Dom dom;
        for (auto _ : state) {
          for (const auto& path : queries) {
            auto found = dom.contains(path);
            benchmark::DoNotOptimize(found);
          }
        }
        state.SetItemsProcessed(state.iterations() * queries.size());
      });
  benchmark::RegisterBenchmark(("build_and_lookup_32/" + name).c_str(),
                               [](benchmark::State& state) {
                                 for (auto _ : state) {
                                   Dom dom;
                                   for (const auto& path : queries) {
                                     auto found = dom.contains(path);
                                     benchmark::DoNotOptimize(found);
                                   }
                                 }
                               });
}

}  // namespace

int main(int argc, char** argv) {
  if (!verify()) {
    std::cerr << "DOM lookup results differ\n";
    return 1;
  }
  register_cases<UnifiedDom>("HosqDom");
  register_cases<YyDom>("yyjson");
  register_processing<YyIndexedRows>("yyjson_row_index");
  benchmark::Initialize(&argc, argv);
  if (benchmark::ReportUnrecognizedArguments(argc, argv)) return 2;
  benchmark::RunSpecifiedBenchmarks();
  benchmark::Shutdown();
}
