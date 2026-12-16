#pragma once

#include <cbor.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string_view>

#include "record.hh"

namespace hosq_bench::cbor_bench {

inline auto build_cbor_integer(std::uint64_t value, bool negative = false)
    -> cbor_item_t* {
  if (value <= UINT8_MAX) {
    const auto n = static_cast<std::uint8_t>(value);
    return negative ? cbor_build_negint8(n) : cbor_build_uint8(n);
  }
  if (value <= UINT16_MAX) {
    const auto n = static_cast<std::uint16_t>(value);
    return negative ? cbor_build_negint16(n) : cbor_build_uint16(n);
  }
  if (value <= UINT32_MAX) {
    const auto n = static_cast<std::uint32_t>(value);
    return negative ? cbor_build_negint32(n) : cbor_build_uint32(n);
  }
  return negative ? cbor_build_negint64(value) : cbor_build_uint64(value);
}

inline auto build_cbor_int64(std::int64_t value) -> cbor_item_t* {
  return value < 0
             ? build_cbor_integer(static_cast<std::uint64_t>(-(value + 1)), true)
             : build_cbor_integer(static_cast<std::uint64_t>(value));
}

inline auto checked_cbor_item(cbor_item_t* item) -> cbor_item_t* {
  if (item == nullptr) std::abort();
  return item;
}

inline void add_cbor_field(cbor_item_t* map, const char* key,
                           cbor_item_t* value) {
  if (!cbor_map_add(map, {cbor_move(checked_cbor_item(cbor_build_string(key))),
                          cbor_move(checked_cbor_item(value))})) {
    std::abort();
  }
}

inline void push_cbor_item(cbor_item_t* array, cbor_item_t* item) {
  if (!cbor_array_push(array, cbor_move(checked_cbor_item(item)))) {
    std::abort();
  }
}

inline auto build_cbor_doc(const PlainDoc& doc) -> cbor_item_t* {
  auto* root = checked_cbor_item(cbor_new_definite_map(1));
  auto* arr = checked_cbor_item(cbor_new_definite_array(doc.records.size()));
  for (const auto& r : doc.records) {
    auto* rec = checked_cbor_item(cbor_new_definite_map(7));
    add_cbor_field(rec, "active", cbor_build_bool(r.active));
    add_cbor_field(rec, "count", build_cbor_int64(r.count));
    add_cbor_field(rec, "id", build_cbor_integer(r.id));
    add_cbor_field(rec, "name",
                   cbor_build_stringn(r.name.data(), r.name.size()));
    add_cbor_field(rec, "ratio", cbor_build_float8(r.ratio));
    auto* samples = checked_cbor_item(cbor_new_definite_array(r.samples.size()));
    for (double sample : r.samples)
      push_cbor_item(samples, cbor_build_float8(sample));
    add_cbor_field(rec, "samples", samples);
    auto* scores = checked_cbor_item(cbor_new_definite_array(r.scores.size()));
    for (auto s : r.scores) push_cbor_item(scores, build_cbor_int64(s));
    add_cbor_field(rec, "scores", scores);
    push_cbor_item(arr, rec);
  }
  add_cbor_field(root, "records", arr);
  return root;
}

struct LibcborBuffer {
  std::unique_ptr<unsigned char, decltype(&std::free)> data{nullptr, &std::free};
  std::size_t capacity = 0;
  std::size_t size = 0;
};

struct LibcborWriter {
  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }

  static auto make_buffer() -> LibcborBuffer { return {}; }

  static void write_target(const PlainDoc& doc, LibcborBuffer& out) {
    auto* root = build_cbor_doc(doc);
    out.size = out.data ? cbor_serialize(root, out.data.get(), out.capacity) : 0;
    if (out.size == 0) {
      unsigned char* data = nullptr;
      out.size = cbor_serialize_alloc(root, &data, &out.capacity);
      if (out.size == 0 || data == nullptr) std::abort();
      out.data.reset(data);
    }
    cbor_decref(&root);
  }

  static auto bytes(const LibcborBuffer& out) -> std::string_view {
    return {reinterpret_cast<const char*>(out.data.get()), out.size};
  }
};

}  // namespace hosq_bench::cbor_bench
