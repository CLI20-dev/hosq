#pragma once

#include <cbor.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>

#include "record.hh"

namespace hosq_bench::cbor_bench {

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

using CborDocument =
    std::unique_ptr<cbor_item_t, decltype(&cbor_intermediate_decref)>;

struct LibcborReader {
  static auto read_target(std::string_view wire) -> CborDocument {
    cbor_load_result result{};
    CborDocument doc(
        cbor_load(reinterpret_cast<const unsigned char*>(wire.data()),
                  wire.size(), &result),
        &cbor_intermediate_decref);
    if (!doc || result.error.code != CBOR_ERR_NONE || result.read != wire.size())
      std::abort();
    return doc;
  }

  static auto records(const CborDocument& doc_handle) -> PlainDoc {
    const auto* root = doc_handle.get();
    if (!cbor_isa_map(root)) std::abort();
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

    return doc;
  }
};

}  // namespace hosq_bench::cbor_bench
