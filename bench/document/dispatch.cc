// Paired changes to key order and value order in binary DOM reads.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <string_view>

#include "hosq/document.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"

namespace {

using hosq::Document;
constexpr std::array values = {"42",   "-92",  "1024",      "1.25",
                               "true", "null", "\"alpha\"", "\"beta\""};
constexpr int rows = 1024;
constexpr int iterations = 32;
using Order = std::array<std::size_t, values.size()>;

auto fixture(unsigned mode) -> Document<> {
  std::mt19937 keys(123), kinds(456);
  std::string json = R"({"rows":[)";
  for (int row = 0; row < rows; ++row) {
    if (row) json += ',';
    json += '{';
    Order k{}, v{};
    std::iota(k.begin(), k.end(), 0);
    v = k;
    if (mode & 1U) std::shuffle(k.begin(), k.end(), keys);
    if (mode & 2U) std::shuffle(v.begin(), v.end(), kinds);
    for (std::size_t col = 0; col < k.size(); ++col) {
      if (col) json += ',';
      json += "\"column" + std::to_string(k[col]) + "\":";
      json += values[v[col]];
    }
    json += '}';
  }
  json += "]}";
  Document<> doc;
  doc.assign(std::move(json));
  if (hosq::parse<hosq::json::Reader<>>(doc)) std::abort();
  return doc;
}

template <class R, class W>
void measure(std::string_view format, const std::array<Document<>, 4>& source) {
  std::array<std::string, 4> wire;
  std::array<Document<>, 4> docs;
  std::array<unsigned, 4> order = {0, 1, 2, 3};
  for (auto i : order) {
    if (hosq::dump<W>(*source[i], wire[i]) ||
        wire[i].size() != wire.front().size())
      std::abort();
    docs[i].assign(wire[i]);
    if (hosq::parse<R>(docs[i])) std::abort();
    std::string output;
    if (hosq::dump<W>(*docs[i], output) || output != wire[i]) std::abort();
  }
  std::mt19937 rng(740);
  for (int round = 0; round < 16; ++round) {
    std::shuffle(order.begin(), order.end(), rng);
    for (auto i : order) {
      auto& doc = docs[i];
      auto start = std::chrono::steady_clock::now();
      for (int n = 0; n < iterations; ++n) {
        doc.reset();
        doc.assign(wire[i]);
        if (hosq::parse<R>(doc)) std::abort();
        const auto* volatile keep = &*doc;
        (void)keep;
      }
      const double us = std::chrono::duration<double, std::micro>(
                            std::chrono::steady_clock::now() - start)
                            .count() /
                        iterations;
      std::cout << format << ',' << round << ',' << (i & 1U) << ',' << (i >> 1)
                << ',' << wire[i].size() << ',' << us << '\n';
    }
  }
}

}  // namespace

int main() {
  std::array source = {fixture(0), fixture(1), fixture(2), fixture(3)};
  std::cout << "format,round,shuffled_keys,shuffled_values,bytes,us\n";
  measure<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>>("msgpack", source);
  measure<hosq::cbor::Reader<>, hosq::cbor::Writer<>>("cbor", source);
  measure<hosq::bson::Reader<>, hosq::bson::Writer<>>("bson", source);
}
