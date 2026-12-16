#pragma once

#include <yyjson.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "bench_glaze.hh"

namespace hosq_bench::json_cases::natural_earth {

struct YyjsonCodec {
  using Document = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;

  struct Buffer {
    std::unique_ptr<char, decltype(&std::free)> data{nullptr, &std::free};
    std::size_t size = 0;
  };

  static auto read_target(std::string_view wire) -> Document {
    Document doc(yyjson_read(wire.data(), wire.size(), 0), &yyjson_doc_free);
    if (!doc) std::abort();
    return doc;
  }

  static auto make_buffer() -> Buffer { return {}; }

  static void write_target(const Document& doc, Buffer& out) {
    out.data.reset(yyjson_write(doc.get(), 0, &out.size));
    if (!out.data) std::abort();
  }

  static auto bytes(const Buffer& out) -> std::string_view {
    return {out.data.get(), out.size};
  }

  static auto semantic(const Document& doc) {
    auto out = make_buffer();
    write_target(doc, out);
    return nlohmann::json::parse(bytes(out));
  }
};

namespace yytyped {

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

template <class Plain>
struct Model {
  static auto read_target(std::string_view wire) -> Plain {
    auto doc = YyjsonCodec::read_target(wire);
    Plain out;
    extract(yyjson_doc_get_root(doc.get()), out);
    return out;
  }

  static auto semantic(const Plain& value) {
    return Glaze<Plain>::semantic(value);
  }
};

}  // namespace yytyped

}  // namespace hosq_bench::json_cases::natural_earth
