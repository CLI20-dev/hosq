#pragma once

#include <yyjson.h>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <nlohmann/json.hpp>
#include <string_view>

#include "consume.hh"

namespace hosq_bench::json_cases::translation_map {

struct YyjsonCodec {
  using Document = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;

  struct Buffer {
    std::unique_ptr<char, decltype(&std::free)> data{nullptr, &std::free};
    std::size_t size = 0;

    operator std::string_view() const { return {data.get(), size}; }
  };

  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      Document doc(yyjson_read(wire.data(), wire.size(), 0), &yyjson_doc_free);
      if (!doc) std::abort();
      consume(state, doc);
    }
  }

  static void write_target(auto& state, const Document& doc) {
    for (auto _ : state) {
      Buffer out{};
      out.data.reset(yyjson_write(doc.get(), 0, &out.size));
      if (!out.data) std::abort();
      consume(state, std::string_view(out));
    }
  }

  static auto to_json(const Document& doc) {
    nlohmann::json result;
    std::array once{[&](std::string_view output) { result = nlohmann::json::parse(output); }};
    write_target(once, doc);
    return result;
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> Document {
    Document doc(yyjson_read(wire.data(), wire.size(), 0), &yyjson_doc_free);
    if (!doc) std::abort();
    return doc;
  }
};

}  // namespace hosq_bench::json_cases::translation_map
