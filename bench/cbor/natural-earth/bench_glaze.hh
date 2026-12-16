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

#include "consume.hh"

namespace hosq_bench::cbor_cases::natural_earth {

struct CrsProperties {
  std::string name;
};

struct Crs {
  std::string type;
  CrsProperties properties;
};

struct LandProperties {
  std::int64_t scalerank;
  std::string featurecla;
  double min_zoom;
};

struct Geometry {
  std::string type;
  std::vector<std::vector<std::vector<double>>> coordinates;
};

struct Feature {
  std::string type;
  LandProperties properties;
  std::vector<double> bbox;
  Geometry geometry;
};

struct NaturalEarth {
  std::string type;
  std::string name;
  Crs crs;
  std::vector<Feature> features;
  std::vector<double> bbox;
};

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

  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      Doc doc;
      if (auto e = glz::read<options>(doc, wire)) {
        std::cerr << glz::format_error(e, wire) << '\n';
        std::abort();
      }
      consume(state, doc);
    }
  }

  static void write_target(auto& state, const Doc& doc) {
    for (auto _ : state) {
      std::string out;
      if (auto e = glz::write<options>(doc, out)) {
        std::cerr << glz::format_error(e, out) << '\n';
        std::abort();
      }
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> Doc {
    Doc doc;
    if (auto e = glz::read<options>(doc, wire)) {
      std::cerr << glz::format_error(e, wire) << '\n';
      std::abort();
    }
    return doc;
  }
};

using GlazeTyped = Glaze<NaturalEarth>;

using GlazeGeneric = Glaze<glz::generic_u64>;

}  // namespace hosq_bench::cbor_cases::natural_earth
