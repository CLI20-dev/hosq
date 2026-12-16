#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "suite.hh"
#include "verify/value.hh"

namespace hosq_bench::workloads {

template <class Writer, class Reference>
auto load_profile(const std::string& name, std::string_view format, InputOrder order) {
  auto path = fixture_root() / format / name / ("input." + std::string(format));
  auto wire = read_case_input(path);
  auto plain = Reference::records(Reference::read_model(wire));
  if (order.regenerate) wire = make_wire<Writer>(plain, order.seed);
  record_wire_context(name, wire);
  return std::make_shared<const Input>(std::move(wire), verify::digest(verify::value(plain)));
}

}  // namespace hosq_bench::workloads
