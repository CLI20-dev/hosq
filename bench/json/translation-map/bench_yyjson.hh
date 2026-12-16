#pragma once

#include <yyjson.h>

#include <cstddef>
#include <cstdlib>
#include <memory>
#include <nlohmann/json.hpp>
#include <string_view>

namespace hosq_bench::json_cases::translation_map {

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

}  // namespace hosq_bench::json_cases::translation_map
