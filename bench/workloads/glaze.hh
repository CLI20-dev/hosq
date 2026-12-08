#pragma once

#include <glaze.hh>
#include <glaze/json.hpp>

#include "workloads/wire.hh"

namespace hosq_bench::workloads {

template <auto Format, class Doc>
struct GlazeModel : GlazeCodec<Format, Doc> {
  static auto semantic(const Doc& doc) {
    std::string bytes;
    if (auto error = glz::write_json(doc, bytes))
      throw std::runtime_error(glz::format_error(error, bytes));
    return nlohmann::json::parse(bytes);
  }
};

}  // namespace hosq_bench::workloads
