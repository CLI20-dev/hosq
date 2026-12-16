#pragma once

#include <bson/bson.h>

#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <utility>

#include "record.hh"

namespace hosq_bench::bson_bench {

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
    if (!bson_init_static(&document,
                          reinterpret_cast<const std::uint8_t*>(wire.data()),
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

struct LibbsonReader {
  static auto read_target(std::string_view wire) -> BsonView {
    return BsonView(wire);
  }

  static auto records(const BsonView& view) -> PlainDoc {
    PlainDoc out;
    bson_iter_t iter;
    if (!bson_iter_init(&iter, &view.document)) std::abort();
    while (bson_iter_next(&iter)) {
      if (std::string_view(bson_iter_key(&iter)) != "records") continue;
      bson_iter_t arr_iter;
      if (!bson_iter_recurse(&iter, &arr_iter)) std::abort();
      while (bson_iter_next(&arr_iter)) {
        bson_iter_t rec_iter;
        if (!bson_iter_recurse(&arr_iter, &rec_iter)) std::abort();
        PlainRecord r;
        while (bson_iter_next(&rec_iter)) {
          std::string_view key(bson_iter_key(&rec_iter));
          if (key == "id") {
            r.id = static_cast<std::uint64_t>(bson_iter_as_int64(&rec_iter));
          } else if (key == "name") {
            std::uint32_t len = 0;
            const char* s = bson_iter_utf8(&rec_iter, &len);
            if (s == nullptr) std::abort();
            r.name.assign(s, len);
          } else if (key == "count") {
            r.count = bson_iter_as_int64(&rec_iter);
          } else if (key == "ratio") {
            r.ratio = bson_iter_double(&rec_iter);
          } else if (key == "active") {
            r.active = bson_iter_bool(&rec_iter);
          } else if (key == "samples") {
            bson_iter_t sample_iter;
            if (!bson_iter_recurse(&rec_iter, &sample_iter)) std::abort();
            while (bson_iter_next(&sample_iter)) {
              if (!BSON_ITER_HOLDS_DOUBLE(&sample_iter)) std::abort();
              r.samples.push_back(bson_iter_double(&sample_iter));
            }
          } else if (key == "scores") {
            bson_iter_t s_iter;
            if (!bson_iter_recurse(&rec_iter, &s_iter)) std::abort();
            while (bson_iter_next(&s_iter)) {
              r.scores.push_back(bson_iter_as_int64(&s_iter));
            }
          }
        }
        out.records.push_back(std::move(r));
      }
    }
    return out;
  }
};

}  // namespace hosq_bench::bson_bench
