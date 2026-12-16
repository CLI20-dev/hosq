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

namespace hosq_bench::json_cases::geonames {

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

template <class T>
void extract(yyjson_val* value, std::vector<T>& out) {
  require(yyjson_is_arr(value));
  out.reserve(yyjson_arr_size(value));
  std::size_t i{}, n{};
  yyjson_val* item{};
  yyjson_arr_foreach(value, i, n, item) { extract(item, out.emplace_back()); }
}

inline void extract(yyjson_val* obj, Geonames& out) {
  require(yyjson_obj_size(obj) == 1);
  extract(yyjson_obj_get(obj, "cities"), out.cities);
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

}  // namespace hosq_bench::json_cases::geonames
