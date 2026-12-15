#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>

#include "../../support/yyjson.hh"
#include "hosq/document.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"

namespace {
namespace t = hosq::types;
using hosq_bench::YyjsonCodec;

struct Record {
  hosq::Field<"active", t::Bool> active;
  hosq::Field<"count", t::Int64> count;
  hosq::Field<"id", t::Uint64> id;
  hosq::Field<"name", t::String> name;
  hosq::Field<"ratio", t::Float64> ratio;
  hosq::Field<"samples", t::Array<t::Float64>> samples;
  hosq::Field<"scores", t::Array<t::Int64>> scores;
};

struct Root {
  hosq::Field<"records",
              t::Array<hosq::Elem<hosq::scan::object | hosq::decode::to<Record> |
                                      hosq::store::assign,
                                  hosq::encode::value>>>
      records;
};

template <class T>
void read(std::string_view wire, std::string* output) {
  hosq::Document<T> doc;
  doc.assign(wire);
  if (hosq::parse<hosq::json::Reader<>>(doc)) std::abort();
  if (output && hosq::dump<hosq::json::Writer<>>(*doc, *output)) std::abort();
  asm volatile("" : : "g"(&doc) : "memory");
}

void read_yyjson(std::string_view wire, std::string*) {
  auto doc = YyjsonCodec::read(wire);
  asm volatile("" : : "g"(doc.get()) : "memory");
}

struct Job {
  const char* label;
  void (*parse)(std::string_view, std::string*);
};

void compare(const std::filesystem::path& root, const char* name) {
  std::ifstream file(root / name / "input.json", std::ios::binary);
  if (!file) throw std::runtime_error("missing input for " + std::string(name));
  const std::string original(std::istreambuf_iterator<char>(file), {});
  // The checked-in rows already have randomized keys. Serialize the typed
  // view once to obtain the matching declaration-order control.
  std::string declared;
  read<Root>(original, &declared);
  if (original == declared || original.size() != declared.size())
    throw std::runtime_error("expected two distinct equal-length layouts");

  const auto reference = YyjsonCodec::read(original);
  const auto check = [&](std::string_view wire) {
    const auto doc = YyjsonCodec::read(wire);
    if (!yyjson_equals(yyjson_doc_get_root(reference.get()),
                       yyjson_doc_get_root(doc.get())))
      throw std::runtime_error("record values changed");
  };
  const std::array<std::string_view, 2> inputs{original, declared};
  constexpr std::array jobs{Job{"typed-span", read<Root>},
                            Job{"dom", read<hosq::Dom>},
                            Job{"yyjson", read_yyjson}};
  for (auto input : inputs) {
    check(input);
    for (auto job : jobs) {
      std::string output;
      job.parse(input, &output);
      if (job.parse != read_yyjson) check(output);
    }
  }

  std::mt19937 rng(8921);
  std::array<std::size_t, jobs.size() * inputs.size()> order;
  std::iota(order.begin(), order.end(), 0);
  using Clock = std::chrono::steady_clock;
  constexpr int repeats = 32;
  for (int block = -1; block < 21; ++block) {
    std::shuffle(order.begin(), order.end(), rng);
    for (auto i : order) {
      const auto job = jobs[i / inputs.size()];
      const auto input = inputs[i % inputs.size()];
      const auto start = Clock::now();
      for (int n = 0; n < repeats; ++n) job.parse(input, nullptr);
      const std::chrono::duration<double, std::micro> elapsed =
          Clock::now() - start;
      if (block >= 0)
        std::cout << name << ',' << (i % inputs.size() ? "declared" : "random")
                  << ',' << job.label << ',' << block << ',' << input.size()
                  << ',' << elapsed.count() / repeats << '\n';
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  std::cout << "case,order,reader,block,bytes,us_per_doc\n";
  for (const auto* name : {"mixed-types", "sparse-short"})
    compare(argv[1], name);
}
