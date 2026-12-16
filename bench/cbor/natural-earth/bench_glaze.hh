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

struct GlazeTyped : Glaze<NaturalEarth> {
  static auto prepare(const workloads::DocumentInput& input) {
    const auto doc = read_target(input.wire);
    LandCollection<cbor_bench::OrdinaryCborArray<double>> model{
        doc.type, doc.name, doc.crs, {}, {}};
    model.bbox.assign(doc.bbox);
    for (const auto& feature : doc.features) {
      auto& out = model.features.emplace_back();
      out.type = feature.type;
      out.properties = feature.properties;
      out.bbox.assign(feature.bbox);
      out.geometry.type = feature.geometry.type;
      for (const auto& ring : feature.geometry.coordinates) {
        auto& points = out.geometry.coordinates.emplace_back();
        for (const auto& point : ring) points.emplace_back().assign(point);
      }
    }
    return model;
  }
};

using GlazeGeneric = Glaze<glz::generic_u64>;

}  // namespace hosq_bench::cbor_cases::natural_earth
