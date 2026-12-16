#pragma once

#include "verify/libbson.hh"
#include "workloads/run.hh"
#include "write/bson/libbson.hh"

namespace hosq_bench::bson_cases::long_unicode {

using namespace hosq_bench::workloads;

struct NativeBson : bson_bench::LibbsonReader {
  using Writer = bson_bench::LibbsonWriter;

  static auto make_buffer() { return Writer::make_buffer(); }

  static auto bytes(const bson_bench::LibbsonBuffer& out) {
    return Writer::bytes(out);
  }

  static auto semantic(const bson_bench::BsonView& doc) {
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
        if (!(array ? bson_append_array_end(&out, &child)
                    : bson_append_document_end(&out, &child)))
          std::abort();
      } else if (!bson_append_iter(&out, key, len, &iter))
        std::abort();
    }
  }

  static void write_target(const bson_bench::BsonView& doc,
                           bson_bench::LibbsonBuffer& out) {
    bson_iter_t iter;
    if (!bson_iter_init(&iter, &doc.document)) std::abort();
    append(iter, out.doc());
  }
};

using Reference = bson_bench::LibbsonReader;
using ReferenceWriter = bson_bench::LibbsonWriter;

// BSON_VALIDATE_NONE still checks keys. Include string values for the DOM
// comparison, while allowing embedded NULs in length-prefixed UTF-8 values.
struct Utf8Bson : NativeBson {
  static auto read_target(std::string_view wire) -> bson_bench::BsonView {
    return bson_bench::BsonView(wire, true);
  }
};

}  // namespace hosq_bench::bson_cases::long_unicode
