#pragma once

#include <yyjson.h>

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "workloads/geonames.hh"
#include "workloads/glaze.hh"
#include "workloads/natural-earth.hh"
#include "yyjson.hh"

namespace hosq_bench::workloads::yytyped {

inline void require(bool ok) {
  if (!ok) [[unlikely]]
    throw std::runtime_error("Invalid yyjson record");
}

inline auto text(yyjson_val* value) -> std::string_view {
  require(yyjson_is_str(value));
  return {yyjson_get_str(value), yyjson_get_len(value)};
}

inline auto integer(yyjson_val* value) -> std::int64_t {
  require(yyjson_is_sint(value) ||
          (yyjson_is_uint(value) &&
           yyjson_get_uint(value) <= std::numeric_limits<std::int64_t>::max()));
  return yyjson_get_sint(value);
}

inline auto number(yyjson_val* value) -> double {
  require(yyjson_is_num(value));
  return yyjson_get_num(value);
}

template <class T>
void extract(yyjson_val* value, std::vector<T>& out);

inline void extract(yyjson_val* value, double& out) { out = number(value); }

inline void extract(yyjson_val* obj, City& city) {
  require(yyjson_obj_size(obj) == 8);
  std::size_t i{}, n{};
  yyjson_val *key{}, *value{};
  unsigned seen = 0;
  yyjson_obj_foreach(obj, i, n, key, value) {
    const auto name = text(key);
    if (name == "id") {
      city.id = integer(value);
      seen |= 1;
    } else if (name == "name") {
      city.name = text(value);
      seen |= 2;
    } else if (name == "ascii_name") {
      city.ascii_name = text(value);
      seen |= 4;
    } else if (name == "latitude") {
      city.latitude = number(value);
      seen |= 8;
    } else if (name == "longitude") {
      city.longitude = number(value);
      seen |= 16;
    } else if (name == "country") {
      city.country = text(value);
      seen |= 32;
    } else if (name == "population") {
      city.population = integer(value);
      seen |= 64;
    } else if (name == "timezone") {
      city.timezone = text(value);
      seen |= 128;
    }
  }
  require(seen == 255);
}

inline void extract(yyjson_val* obj, Feature& out) {
  require(yyjson_obj_size(obj) == 4);
  out.type = text(yyjson_obj_get(obj, "type"));
  auto* props = yyjson_obj_get(obj, "properties");
  require(yyjson_obj_size(props) == 3);
  out.properties.scalerank = integer(yyjson_obj_get(props, "scalerank"));
  out.properties.featurecla = text(yyjson_obj_get(props, "featurecla"));
  out.properties.min_zoom = number(yyjson_obj_get(props, "min_zoom"));
  extract(yyjson_obj_get(obj, "bbox"), out.bbox);
  auto* geom = yyjson_obj_get(obj, "geometry");
  require(yyjson_obj_size(geom) == 2);
  out.geometry.type = text(yyjson_obj_get(geom, "type"));
  extract(yyjson_obj_get(geom, "coordinates"), out.geometry.coordinates);
}

template <class T>
void extract(yyjson_val* value, std::vector<T>& out) {
  require(yyjson_is_arr(value));
  out.reserve(yyjson_arr_size(value));
  std::size_t i{}, n{};
  yyjson_val* item{};
  yyjson_arr_foreach(value, i, n, item) { extract(item, out.emplace_back()); }
}

inline void extract(yyjson_val* obj, NaturalEarth& out) {
  require(yyjson_obj_size(obj) == 5);
  out.type = text(yyjson_obj_get(obj, "type"));
  out.name = text(yyjson_obj_get(obj, "name"));
  auto* crs = yyjson_obj_get(obj, "crs");
  require(yyjson_obj_size(crs) == 2);
  out.crs.type = text(yyjson_obj_get(crs, "type"));
  auto* props = yyjson_obj_get(crs, "properties");
  require(yyjson_obj_size(props) == 1);
  out.crs.properties.name = text(yyjson_obj_get(props, "name"));
  extract(yyjson_obj_get(obj, "features"), out.features);
  extract(yyjson_obj_get(obj, "bbox"), out.bbox);
}

inline void extract(yyjson_val* obj, Geonames& out) {
  require(yyjson_obj_size(obj) == 1);
  extract(yyjson_obj_get(obj, "cities"), out.cities);
}

template <class Plain>
struct Model {
  static auto read(std::string_view wire) -> Plain {
    auto doc = YyjsonCodec::read(wire);
    Plain out;
    extract(yyjson_doc_get_root(doc.get()), out);
    return out;
  }

  static auto semantic(const Plain& value) {
    return GlazeModel<glz::JSON, Plain>::semantic(value);
  }
};

}  // namespace hosq_bench::workloads::yytyped
