#pragma once

#include <bson/bson.h>

#include <cstdint>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <string_view>
#include <utility>

#include "consume.hh"

namespace hosq_bench::bson_cases::translation_map {

// libbson 1.30.3 checks keys in bson_validate(), but accepts malformed
// UTF-8 in nested string values. Visit the benchmark's string values too.
inline auto valid_values(bson_iter_t& it) -> bool {
  while (bson_iter_next(&it)) {
    if (BSON_ITER_HOLDS_UTF8(&it)) {
      std::uint32_t size{};
      const char* text = bson_iter_utf8(&it, &size);
      if (!bson_utf8_validate(text, size, true)) return false;
    } else if (BSON_ITER_HOLDS_DOCUMENT(&it) || BSON_ITER_HOLDS_ARRAY(&it)) {
      bson_iter_t child;
      if (!bson_iter_recurse(&it, &child) || !valid_values(child)) return false;
    }
  }
  return true;
}

// libbson keeps pointers into both the input and this handle.
struct BsonView {
  bson_t document;

  explicit BsonView(std::string_view wire, bool check_values = false) {
    if (!bson_init_static(&document, reinterpret_cast<const std::uint8_t*>(wire.data()),
                          wire.size()) ||
        !bson_validate(&document, BSON_VALIDATE_NONE, nullptr))
      std::abort();
    if (check_values) {
      bson_iter_t it;
      if (!bson_iter_init(&it, &document) || !valid_values(it)) std::abort();
    }
  }

  BsonView(const BsonView&) = delete;
  auto operator=(const BsonView&) -> BsonView& = delete;

  ~BsonView() { bson_destroy(&document); }
};

struct NativeBson {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      auto result = BsonView(wire);
      consume(state, result);
    }
  }

  struct Buffer {
    bson_t document;

    Buffer() { bson_init(&document); }

    Buffer(const Buffer&) = delete;
    auto operator=(const Buffer&) -> Buffer& = delete;

    ~Buffer() { bson_destroy(&document); }

    operator std::string_view() const {
      return {reinterpret_cast<const char*>(bson_get_data(&document)), document.len};
    }
  };

  static auto to_json(const BsonView& doc) {
    const auto* data = bson_get_data(&doc.document);
    return nlohmann::json::from_bson(data, data + doc.document.len);
  }

  static void append(bson_iter_t& iter, bson_t& out) {
    while (bson_iter_next(&iter)) {
      const auto* key = bson_iter_key(&iter);
      const auto len = static_cast<int>(bson_iter_key_len(&iter));
      const bool array = BSON_ITER_HOLDS_ARRAY(&iter);
      if (array || BSON_ITER_HOLDS_DOCUMENT(&iter)) {
        bson_t child;
        bson_iter_t nested;
        if (!bson_iter_recurse(&iter, &nested) ||
            !(array ? bson_append_array_begin(&out, key, len, &child)
                    : bson_append_document_begin(&out, key, len, &child)))
          std::abort();
        append(nested, child);
        if (!(array ? bson_append_array_end(&out, &child) : bson_append_document_end(&out, &child)))
          std::abort();
      } else if (!bson_append_iter(&out, key, len, &iter))
        std::abort();
    }
  }

  static void write_target(auto& state, const BsonView& doc) {
    for (auto _ : state) {
      Buffer out{};
      bson_iter_t iter;
      if (!bson_iter_init(&iter, &doc.document)) std::abort();
      append(iter, out.document);
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> BsonView { return BsonView(wire); }
};

// BSON_VALIDATE_NONE still checks keys. Include string values for the DOM
// comparison, while allowing embedded NULs in length-prefixed UTF-8 values.
struct Utf8Bson : NativeBson {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      auto result = BsonView(wire, true);
      consume(state, result);
    }
  }
};

}  // namespace hosq_bench::bson_cases::translation_map
