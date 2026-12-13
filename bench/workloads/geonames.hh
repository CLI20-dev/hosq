#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct City {
  std::int64_t id;
  std::string name;
  std::string ascii_name;
  double latitude;
  double longitude;
  std::string country;
  std::int64_t population;
  std::string timezone;
};

struct CityFields {
  hosq::Field<"id", t::Int64> id;
  hosq::Field<"name", t::OwnedString> name;
  hosq::Field<"ascii_name", t::OwnedString> ascii_name;
  hosq::Field<"latitude", t::Float64> latitude;
  hosq::Field<"longitude", t::Float64> longitude;
  hosq::Field<"country", t::OwnedString> country;
  hosq::Field<"population", t::Int64> population;
  hosq::Field<"timezone", t::OwnedString> timezone;
};

struct Geonames {
  std::vector<City> cities;
};

struct GeonamesFields {
  hosq::Field<"cities", t::Vector<Object<CityFields>>> cities;
};

}  // namespace hosq_bench::workloads
