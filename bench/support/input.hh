#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <random>
#include <string>
#include <variant>
#include <vector>

#include "hosq/hosq.hh"
#include "record.hh"

namespace hosq_bench {

struct Input {
  std::string name;
  PlainDoc plain;
  std::string wire;
};

template <class Writer>
auto make_wire(const PlainDoc& plain, std::optional<std::uint32_t> seed)
    -> std::string {
  using Value =
      std::variant<bool, std::int64_t, std::uint64_t, double, std::string,
                   std::vector<std::int64_t>, std::vector<double>>;
  using Row = hosq::MappingValue<std::string, Value>;
  hosq::MappingValue<std::string, std::vector<Row>> doc;
  auto& rows = doc.emplace_back("records", std::vector<Row>{}).second;
  std::mt19937 rng(seed.value_or(0));
  for (const auto& r : plain.records) {
    auto& row = rows.emplace_back();
    row.emplace_back("active", r.active);
    row.emplace_back("count", r.count);
    row.emplace_back("id", r.id);
    row.emplace_back("name", r.name);
    row.emplace_back("ratio", r.ratio);
    row.emplace_back("samples", r.samples);
    row.emplace_back("scores", r.scores);
    if (seed) std::shuffle(row.begin(), row.end(), rng);
  }
  std::string out;
  Writer writer(out);
  if (!hosq::ext::EncodeValue<Writer>{}(doc, writer)) std::abort();
  (void)writer.write(hosq::WriteRequest{
      .length = 0, .type = hosq::TokenType::End, .context = 0});
  if (writer.error()) std::abort();
  return out;
}

}  // namespace hosq_bench
