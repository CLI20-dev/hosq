#pragma once

#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <glaze/cbor.hpp>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "workloads/run.hh"
#include "write/cbor/glaze_arrays.hh"

namespace hosq_bench::cbor_cases::station_window {

template <template <class...> class Array>
struct StationColumns {
  std::string station_code;
  std::int64_t first_epoch_ms;
  std::uint32_t sample_period_ms;
  Array<double> celsius;
  Array<std::int32_t> pressure_pa;
  Array<std::int32_t> quality_flags;
};

using StationWindow = StationColumns<std::vector>;

template <class Doc>
struct Glaze {
  struct Options : glz::opts {
    bool validate_trailing_whitespace = false;
  };

  static constexpr auto options = [] {
    Options value{};
    value.format = glz::CBOR;
    return value;
  }();

  static auto read_target(std::string_view wire) -> Doc {
    Doc doc;
    if (auto e = glz::read<options>(doc, wire)) {
      std::cerr << glz::format_error(e, wire) << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }

  static void write_target(const auto& doc, std::string& out) {
    out.clear();
    if (auto e = glz::write<options>(doc, out)) {
      std::cerr << glz::format_error(e, out) << '\n';
      std::abort();
    }
  }

  static auto semantic(const Doc& doc) {
    std::string bytes;
    if (auto error = glz::write_json(doc, bytes))
      throw std::runtime_error(glz::format_error(error, bytes));
    return nlohmann::json::parse(bytes);
  }
};

struct GlazeTyped : Glaze<StationWindow> {
  static auto prepare(const workloads::DocumentInput& input) {
    const auto doc = read_target(input.wire);
    StationColumns<cbor_bench::OrdinaryCborArray> model{
        doc.station_code, doc.first_epoch_ms, doc.sample_period_ms, {}, {}, {}};
    model.celsius.assign(doc.celsius);
    model.pressure_pa.assign(doc.pressure_pa);
    model.quality_flags.assign(doc.quality_flags);
    return model;
  }
};

using GlazeGeneric = Glaze<glz::generic_u64>;

}  // namespace hosq_bench::cbor_cases::station_window
