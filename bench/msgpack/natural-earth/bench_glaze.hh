#pragma once

#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <glaze/glaze.hpp>
#include <glaze/json/generic.hpp>
#include <glaze/msgpack.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "consume.hh"

namespace hosq_bench::msgpack_cases::natural_earth {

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

template <class Numbers>
struct GeometryModel {
  std::string type;
  std::vector<std::vector<Numbers>> coordinates;
};

template <class Numbers>
struct FeatureModel {
  std::string type;
  LandProperties properties;
  Numbers bbox;
  GeometryModel<Numbers> geometry;
};

template <class Numbers>
struct LandCollection {
  std::string type;
  std::string name;
  Crs crs;
  std::vector<FeatureModel<Numbers>> features;
  Numbers bbox;
};

using Geometry = GeometryModel<std::vector<double>>;
using Feature = FeatureModel<std::vector<double>>;
using NaturalEarth = LandCollection<std::vector<double>>;

template <class Doc>
struct Glaze {
  struct Options : glz::opts {
    bool validate_trailing_whitespace = false;
  };

  static constexpr auto options = [] {
    Options value{};
    value.format = glz::MSGPACK;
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

  static void write_target(auto& state, const auto& doc) {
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

}  // namespace hosq_bench::msgpack_cases::natural_earth
