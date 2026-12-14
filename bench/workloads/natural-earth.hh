#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct CrsProperties {
  std::string name;
};

struct CrsPropertiesFields {
  hosq::Field<"name", t::OwnedString> name;
};

struct Crs {
  std::string type;
  CrsProperties properties;
};

struct CrsFields {
  hosq::Field<"type", t::OwnedString> type;
  hosq::Field<"properties", Object<CrsPropertiesFields>> properties;
};

struct LandProperties {
  std::int64_t scalerank;
  std::string featurecla;
  double min_zoom;
};

struct LandPropertiesFields {
  hosq::Field<"scalerank", t::Int64> scalerank;
  hosq::Field<"featurecla", t::OwnedString> featurecla;
  hosq::Field<"min_zoom", t::Float64> min_zoom;
};

struct Geometry {
  std::string type;
  std::vector<std::vector<std::vector<double>>> coordinates;
};

struct GeometryFields {
  hosq::Field<"type", t::OwnedString> type;
  hosq::Field<"coordinates", t::Vector<t::Vector<t::Vector<t::Float64>>>>
      coordinates;
};

struct Feature {
  std::string type;
  LandProperties properties;
  std::vector<double> bbox;
  Geometry geometry;
};

struct FeatureFields {
  hosq::Field<"type", t::OwnedString> type;
  hosq::Field<"properties", Object<LandPropertiesFields>> properties;
  hosq::Field<"bbox", t::Vector<t::Float64>> bbox;
  hosq::Field<"geometry", Object<GeometryFields>> geometry;
};

struct NaturalEarth {
  std::string type;
  std::string name;
  Crs crs;
  std::vector<Feature> features;
  std::vector<double> bbox;
};

struct NaturalEarthFields {
  hosq::Field<"type", t::OwnedString> type;
  hosq::Field<"name", t::OwnedString> name;
  hosq::Field<"crs", Object<CrsFields>> crs;
  hosq::Field<"features", t::Vector<Object<FeatureFields>>> features;
  hosq::Field<"bbox", t::Vector<t::Float64>> bbox;
};

}  // namespace hosq_bench::workloads
