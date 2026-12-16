#pragma once

#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/format/json/writer.hh"
#include "suite.hh"
#include "verify/value.hh"
#include "workloads/wire.hh"

namespace hosq_bench::workloads {

template <class Writer, class Reference = void>
auto load_document(std::string_view name, std::string_view fmt, InputOrder order) {
  const auto root = fixture_root();
  const auto path = fixture_path(root, fmt, name);
  auto wire = read_case_input(path);
  auto source = Json::parse(fmt == "json" ? wire : read_fixture(fixture_path(root, "json", name)));
#ifdef HOSQ_CASE_INPUT
  // Retain canonical key order for seeded runs on the original fixture.
  if (fmt != "json" && wire != read_fixture(path)) {
    source = Reference::to_json(Reference::read_model(wire));
  }
#endif
  if (order.regenerate) {
    std::mt19937 rng(order.seed.value_or(0));
    auto ordered = order.seed ? shuffled(source, rng) : source;
    if (fmt != "json" && name == "natural-earth") normalize_land_numbers(ordered);
    wire = encode_fixture<Writer>(ordered);
  }
  record_wire_context(name, wire);
  return std::make_shared<const Input>(std::move(wire), verify::digest(source));
}

}  // namespace hosq_bench::workloads
