#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "suite.hh"

namespace hosq_bench {

template <class Writer, class Reference>
auto load_profile(const std::string& name, std::string_view format,
                  InputOrder order) {
  auto path = fixture_root() / format / name / ("input." + std::string(format));
  auto wire = read_case_input(path);
  auto plain = Reference::records(Reference::read_target(wire));
  if (order.regenerate) wire = make_wire<Writer>(plain, order.seed);
  record_wire_context(name, wire);
  return std::make_shared<const Input>(name, std::move(plain), std::move(wire));
}

inline bool matches(const auto& doc, const PlainDoc& p) {
  if (doc.records->size() != p.records.size()) return false;
  for (std::size_t i = 0; i < p.records.size(); ++i) {
    const auto& a = (*doc.records)[i];
    const auto& b = p.records[i];
    if (*a.id != b.id || *a.active != b.active || *a.name != b.name ||
        *a.ratio != b.ratio || *a.count != b.count ||
        !std::ranges::equal(*a.scores, b.scores) ||
        !std::ranges::equal(*a.samples, b.samples))
      return false;
  }
  return true;
}

template <class Codec, class Reference>
auto verify_read(const Input& input) -> bool {
  const auto sample = Codec::read_target(input.wire);
  if constexpr (std::same_as<Codec, Reference>) {
    return Reference::records(sample) == input.plain;
  } else if constexpr (requires { sample.records; }) {
    const auto fields = [](const auto& row) {
      return std::tie(row.id, row.name, row.count, row.ratio, row.active,
                      row.scores, row.samples);
    };
    return std::ranges::equal(sample.records, input.plain.records,
                              std::ranges::equal_to{}, fields, fields);
  } else if constexpr (requires { Codec::matches(sample, input.plain); }) {
    return Codec::matches(sample, input.plain);
  } else if constexpr (requires { *sample->records; }) {
    return matches(*sample, input.plain);
  } else {
    auto output = Codec::make_buffer();
    Codec::write_target(sample, output);
    return Reference::records(Reference::read_target(Codec::bytes(output))) ==
           input.plain;
  }
}

template <class Codec, class Reference>
auto verify_write(const auto& model, const Input& input)
    -> std::optional<std::int64_t> {
  auto sample = Codec::make_buffer();
  Codec::write_target(model, sample);
  const auto bytes = Codec::bytes(sample);
  if (Reference::records(Reference::read_target(bytes)) != input.plain)
    return std::nullopt;
  return static_cast<std::int64_t>(bytes.size());
}

}  // namespace hosq_bench
