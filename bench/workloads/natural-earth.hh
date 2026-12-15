#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct CrsProperties {
  std::string name;
};

struct CrsPropertiesFields {
  hosq::Field<"name", t::String> name;
};

struct Crs {
  std::string type;
  CrsProperties properties;
};

struct CrsFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"properties", Object<CrsPropertiesFields>> properties;
};

struct LandProperties {
  std::int64_t scalerank;
  std::string featurecla;
  double min_zoom;
};

struct LandPropertiesFields {
  hosq::Field<"scalerank", t::Int64> scalerank;
  hosq::Field<"featurecla", t::String> featurecla;
  hosq::Field<"min_zoom", t::Float64> min_zoom;
};

template <class Numbers>
struct GeometryModel {
  std::string type;
  std::vector<std::vector<Numbers>> coordinates;
};

struct GeometryFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"coordinates", t::Array<t::Array<t::Array<t::Float64>>>>
      coordinates;
};

template <class Numbers>
struct FeatureModel {
  std::string type;
  LandProperties properties;
  Numbers bbox;
  GeometryModel<Numbers> geometry;
};

struct FeatureFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"properties", Object<LandPropertiesFields>> properties;
  hosq::Field<"bbox", t::Array<t::Float64>> bbox;
  hosq::Field<"geometry", Object<GeometryFields>> geometry;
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

struct NaturalEarthFields {
  hosq::Field<"type", t::String> type;
  hosq::Field<"name", t::String> name;
  hosq::Field<"crs", Object<CrsFields>> crs;
  hosq::Field<"features", t::Array<Object<FeatureFields>>> features;
  hosq::Field<"bbox", t::Array<t::Float64>> bbox;
};

}  // namespace hosq_bench::workloads
