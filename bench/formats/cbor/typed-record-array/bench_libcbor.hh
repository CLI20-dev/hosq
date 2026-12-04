#pragma once

#include <cbor.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto cbor_as_int64(const cbor_item_t* item) -> std::int64_t {
  if (!cbor_isa_uint(item) && !cbor_isa_negint(item)) std::abort();
  const auto value = cbor_get_int(item);
  if (value >
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    std::abort();
  }
  const auto magnitude = static_cast<std::int64_t>(value);
  return cbor_isa_uint(item) ? magnitude : -1 - magnitude;
}

inline auto cbor_as_string_view(const cbor_item_t* item) -> std::string_view {
  if (!cbor_isa_string(item) || !cbor_string_is_definite(item)) std::abort();
  const auto length = cbor_string_length(item);
  if (length == 0) return {};
  return {reinterpret_cast<const char*>(cbor_string_handle(item)), length};
}

inline auto cbor_as_double(const cbor_item_t* item) -> double {
  if (!cbor_is_float(item)) std::abort();
  return cbor_float_get_float(item);
}

inline auto decode_libcbor(std::string_view wire) -> PlainDoc {
  cbor_load_result result{};
  cbor_item_t* root = cbor_load(
      reinterpret_cast<const unsigned char*>(wire.data()), wire.size(), &result);
  if (root == nullptr || result.error.code != CBOR_ERR_NONE ||
      result.read != wire.size() || !cbor_isa_map(root)) {
    std::cerr << "libcbor decode failed\n";
    std::abort();
  }

  PlainDoc doc;
  const std::size_t map_size = cbor_map_size(root);
  const cbor_pair* pairs = cbor_map_handle(root);
  for (std::size_t i = 0; i < map_size; ++i) {
    if (cbor_as_string_view(pairs[i].key) != "records") continue;
    const auto* arr = pairs[i].value;
    if (!cbor_isa_array(arr)) std::abort();
    const std::size_t n = cbor_array_size(arr);
    doc.records.reserve(n);
    const auto* elems = cbor_array_handle(arr);
    for (std::size_t j = 0; j < n; ++j) {
      PlainRecord r;
      const auto* rec = elems[j];
      if (!cbor_isa_map(rec)) std::abort();
      const std::size_t rsize = cbor_map_size(rec);
      const cbor_pair* rpairs = cbor_map_handle(rec);
      for (std::size_t k = 0; k < rsize; ++k) {
        const auto key = cbor_as_string_view(rpairs[k].key);
        const auto* val = rpairs[k].value;
        if (key == "id") {
          if (!cbor_isa_uint(val)) std::abort();
          r.id = cbor_get_int(val);
        } else if (key == "name") {
          r.name.assign(cbor_as_string_view(val));
        } else if (key == "count") {
          r.count = cbor_as_int64(val);
        } else if (key == "ratio") {
          r.ratio = cbor_as_double(val);
        } else if (key == "active") {
          if (!cbor_is_bool(val)) std::abort();
          r.active = cbor_get_bool(val);
        } else if (key == "samples") {
          if (!cbor_isa_array(val)) std::abort();
          const std::size_t size = cbor_array_size(val);
          r.samples.reserve(size);
          const auto* values = cbor_array_handle(val);
          for (std::size_t s = 0; s < size; ++s)
            r.samples.push_back(cbor_as_double(values[s]));
        } else if (key == "scores") {
          if (!cbor_isa_array(val)) std::abort();
          const std::size_t size = cbor_array_size(val);
          r.scores.reserve(size);
          const auto* values = cbor_array_handle(val);
          for (std::size_t s = 0; s < size; ++s)
            r.scores.push_back(cbor_as_int64(values[s]));
        }
      }
      doc.records.push_back(std::move(r));
    }
  }

  cbor_decref(&root);
  return doc;
}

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

struct NativeReference {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }
  static auto read(std::string_view wire) -> PlainDoc {
    return decode_libcbor(wire);
  }
  static auto make_buffer(std::size_t reserve) -> LibcborBuffer {
    LibcborBuffer out;
    if (reserve != 0) {
      out.data.reset(static_cast<unsigned char*>(std::malloc(reserve)));
      if (out.data == nullptr) std::abort();
      out.capacity = reserve;
    }
    return out;
  }
  static void write(const PlainDoc& doc, LibcborBuffer& out) {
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

}  // namespace hosq_bench::typed_record_array
