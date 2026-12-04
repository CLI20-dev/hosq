#pragma once

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "workload.hh"

#include <bson/bson.h>

namespace hosq_bench::bson_typed_record_array {

inline auto decode_libbson(std::string_view wire) -> PlainDoc {
  bson_t doc;
  if (!bson_init_static(&doc, reinterpret_cast<const std::uint8_t*>(wire.data()),
                        wire.size())) {
    std::cerr << "libbson bson_init_static failed\n";
    std::abort();
  }

  PlainDoc out;
  bson_iter_t iter;
  if (!bson_iter_init(&iter, &doc)) std::abort();
  while (bson_iter_next(&iter)) {
    if (std::string_view(bson_iter_key(&iter)) != "records") continue;
    bson_iter_t arr_iter;
    if (!bson_iter_recurse(&iter, &arr_iter)) std::abort();
    out.records.reserve(hosq_bench::kRecordCount);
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
          r.name.assign(s, len);
        } else if (key == "count") {
          r.count = bson_iter_as_int64(&rec_iter);
        } else if (key == "ratio") {
          r.ratio = bson_iter_double(&rec_iter);
        } else if (key == "active") {
          r.active = bson_iter_bool(&rec_iter);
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

inline auto encode_libbson(const PlainDoc& doc, bson_t& root) -> std::size_t {
  bson_reinit(&root);
  bson_t arr;
  BSON_APPEND_ARRAY_BEGIN(&root, "records", &arr);
  char idx_buf[16];
  const char* idx_key = nullptr;
  for (std::uint32_t i = 0; i < doc.records.size(); ++i) {
    const auto& r = doc.records[i];
    std::size_t klen =
        bson_uint32_to_string(i, &idx_key, idx_buf, sizeof(idx_buf));
    bson_t rec;
    bson_append_document_begin(&arr, idx_key, static_cast<int>(klen), &rec);
    BSON_APPEND_BOOL(&rec, "active", r.active);
    BSON_APPEND_INT64(&rec, "count", r.count);
    BSON_APPEND_INT64(&rec, "id", static_cast<std::int64_t>(r.id));
    bson_append_utf8(&rec, "name", 4, r.name.data(),
                     static_cast<int>(r.name.size()));
    BSON_APPEND_DOUBLE(&rec, "ratio", r.ratio);
    bson_t scores;
    BSON_APPEND_ARRAY_BEGIN(&rec, "scores", &scores);
    for (std::uint32_t j = 0; j < r.scores.size(); ++j) {
      std::size_t slen =
          bson_uint32_to_string(j, &idx_key, idx_buf, sizeof(idx_buf));
      bson_append_int64(&scores, idx_key, static_cast<int>(slen), r.scores[j]);
    }
    bson_append_array_end(&rec, &scores);
    bson_append_document_end(&arr, &rec);
  }
  bson_append_array_end(&root, &arr);
  return root.len;
}


}  // namespace hosq_bench::bson_typed_record_array
