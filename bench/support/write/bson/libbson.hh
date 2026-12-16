#pragma once

#include <bson/bson.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "record.hh"

namespace hosq_bench::bson_bench {

inline void encode_libbson(const PlainDoc& doc, bson_t& root) {
  bson_reinit(&root);
  bson_t arr;
  if (!BSON_APPEND_ARRAY_BEGIN(&root, "records", &arr)) std::abort();
  char idx_buf[16];
  const char* idx_key = nullptr;
  for (std::uint32_t i = 0; i < doc.records.size(); ++i) {
    const auto& r = doc.records[i];
    const auto klen =
        bson_uint32_to_string(i, &idx_key, idx_buf, sizeof(idx_buf));
    bson_t rec;
    if (!bson_append_document_begin(&arr, idx_key, static_cast<int>(klen),
                                    &rec) ||
        !BSON_APPEND_BOOL(&rec, "active", r.active) ||
        !BSON_APPEND_INT64(&rec, "count", r.count) ||
        !BSON_APPEND_INT64(&rec, "id", static_cast<std::int64_t>(r.id)) ||
        !bson_append_utf8(&rec, "name", 4, r.name.data(),
                          static_cast<int>(r.name.size())) ||
        !BSON_APPEND_DOUBLE(&rec, "ratio", r.ratio)) {
      std::abort();
    }
    bson_t samples;
    if (!BSON_APPEND_ARRAY_BEGIN(&rec, "samples", &samples)) std::abort();
    for (std::uint32_t j = 0; j < r.samples.size(); ++j) {
      const auto length =
          bson_uint32_to_string(j, &idx_key, idx_buf, sizeof(idx_buf));
      if (!bson_append_double(&samples, idx_key, static_cast<int>(length),
                              r.samples[j])) {
        std::abort();
      }
    }
    if (!bson_append_array_end(&rec, &samples)) std::abort();
    bson_t scores;
    if (!BSON_APPEND_ARRAY_BEGIN(&rec, "scores", &scores)) std::abort();
    for (std::uint32_t j = 0; j < r.scores.size(); ++j) {
      const auto slen =
          bson_uint32_to_string(j, &idx_key, idx_buf, sizeof(idx_buf));
      if (!bson_append_int64(&scores, idx_key, static_cast<int>(slen),
                             r.scores[j])) {
        std::abort();
      }
    }
    if (!bson_append_array_end(&rec, &scores) ||
        !bson_append_document_end(&arr, &rec)) {
      std::abort();
    }
  }
  if (!bson_append_array_end(&root, &arr)) std::abort();
}

class LibbsonBuffer {
 public:
  explicit LibbsonBuffer(std::size_t reserve) {
    if (reserve == 0) {
      bson_init(&fresh_);
      doc_ = &fresh_;
    } else {
      // Seed the caller-owned reserve with a valid, empty BSON document.
      constexpr std::uint8_t empty[] = {5, 0, 0, 0, 0};
      capacity_ = std::max(reserve, sizeof(empty));
      data_ = static_cast<std::uint8_t*>(bson_malloc(capacity_));
      std::copy_n(empty, sizeof(empty), data_);
      doc_ = bson_new_from_buffer(&data_, &capacity_, bson_realloc_ctx, nullptr);
      if (doc_ == nullptr) std::abort();
    }
  }

  LibbsonBuffer(const LibbsonBuffer&) = delete;
  auto operator=(const LibbsonBuffer&) -> LibbsonBuffer& = delete;

  ~LibbsonBuffer() {
    bson_destroy(doc_);
    if (data_ != nullptr) bson_free(data_);
  }

  auto doc() -> bson_t& { return *doc_; }

  auto bytes() const -> std::string_view {
    return {reinterpret_cast<const char*>(bson_get_data(doc_)), doc_->len};
  }

 private:
  bson_t fresh_;
  std::uint8_t* data_ = nullptr;
  std::size_t capacity_ = 0;
  bson_t* doc_ = nullptr;
};

struct LibbsonWriter {
  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }

  static auto make_buffer() -> LibbsonBuffer { return LibbsonBuffer(0); }

  static void write_target(const PlainDoc& doc, LibbsonBuffer& out) {
    encode_libbson(doc, out.doc());
  }

  static auto bytes(const LibbsonBuffer& out) -> std::string_view {
    return out.bytes();
  }
};

}  // namespace hosq_bench::bson_bench
