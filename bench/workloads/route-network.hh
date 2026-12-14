#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct Stop {
  std::string code;
  double latitude;
  double longitude;
};

struct StopFields {
  hosq::Field<"code", t::OwnedString> code;
  hosq::Field<"latitude", t::Float64> latitude;
  hosq::Field<"longitude", t::Float64> longitude;
};

struct Route {
  std::string line;
  bool accessible;
  std::vector<std::string> stops;
};

struct RouteFields {
  hosq::Field<"line", t::OwnedString> line;
  hosq::Field<"accessible", t::Bool> accessible;
  hosq::Field<"stops", t::Vector<t::OwnedString>> stops;
};

struct RouteNetwork {
  std::string agency;
  std::vector<Stop> stops;
  std::vector<Route> routes;
};

struct RouteNetworkFields {
  hosq::Field<"agency", t::OwnedString> agency;
  hosq::Field<"stops", t::Vector<Object<StopFields>>> stops;
  hosq::Field<"routes", t::Vector<Object<RouteFields>>> routes;
};

}  // namespace hosq_bench::workloads
