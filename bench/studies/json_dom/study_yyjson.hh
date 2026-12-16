#pragma once

#include <yyjson.h>

#include <cstddef>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace hosq_bench {

struct YyjsonCodec {
  using Document = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;

  struct Buffer {
    std::unique_ptr<char, decltype(&std::free)> data{nullptr, &std::free};
    std::size_t size = 0;

    operator std::string_view() const { return {data.get(), size}; }
  };

  static auto read(std::string_view wire) -> Document {
    Document doc(yyjson_read(wire.data(), wire.size(), 0), &yyjson_doc_free);
    if (!doc) std::abort();
    return doc;
  }

  static void write(const Document& doc, Buffer& out) {
    out.data.reset(yyjson_write(doc.get(), 0, &out.size));
    if (!out.data) std::abort();
  }
};

}  // namespace hosq_bench
