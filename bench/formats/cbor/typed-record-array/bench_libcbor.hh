#pragma once

#include <cbor.h>

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto cbor_as_int64(const cbor_item_t* item) -> std::int64_t {
  if (cbor_isa_uint(item)) {
    return static_cast<std::int64_t>(cbor_get_int(item));
  }
  if (cbor_isa_negint(item)) {
    return -1 - static_cast<std::int64_t>(cbor_get_int(item));
  }
  std::abort();
}

inline auto cbor_as_string_view(const cbor_item_t* item) -> std::string_view {
  return {reinterpret_cast<const char*>(cbor_string_handle(item)),
          cbor_string_length(item)};
}

inline auto decode_libcbor(std::string_view wire) -> PlainDoc {
  cbor_load_result result{};
  cbor_item_t* root = cbor_load(reinterpret_cast<const cbor_data>(wire.data()),
                                wire.size(), &result);
  if (root == nullptr || result.error.code != CBOR_ERR_NONE ||
      !cbor_isa_map(root)) {
    std::cerr << "libcbor decode failed\n";
    std::abort();
  }

  PlainDoc doc;
  const std::size_t map_size = cbor_map_size(root);
  const cbor_pair* pairs = cbor_map_handle(root);
  for (std::size_t i = 0; i < map_size; ++i) {
    if (cbor_as_string_view(pairs[i].key) != "records") continue;
    cbor_item_t* arr = pairs[i].value;
    const std::size_t n = cbor_array_size(arr);
    doc.records.reserve(n);
    cbor_item_t** elems = cbor_array_handle(arr);
    for (std::size_t j = 0; j < n; ++j) {
      PlainRecord r;
      cbor_item_t* rec = elems[j];
      const std::size_t rsize = cbor_map_size(rec);
      const cbor_pair* rpairs = cbor_map_handle(rec);
      for (std::size_t k = 0; k < rsize; ++k) {
        auto key = cbor_as_string_view(rpairs[k].key);
        cbor_item_t* val = rpairs[k].value;
        if (key == "id") {
          r.id = cbor_get_int(val);
        } else if (key == "name") {
          auto sv = cbor_as_string_view(val);
          r.name.assign(sv.data(), sv.size());
        } else if (key == "count") {
          r.count = cbor_as_int64(val);
        } else if (key == "ratio") {
          r.ratio = cbor_float_get_float(val);
        } else if (key == "active") {
          r.active = cbor_get_bool(val);
        } else if (key == "scores") {
          const std::size_t sn = cbor_array_size(val);
          r.scores.reserve(sn);
          cbor_item_t** selems = cbor_array_handle(val);
          for (std::size_t s = 0; s < sn; ++s) {
            r.scores.push_back(cbor_as_int64(selems[s]));
          }
        }
      }
      doc.records.push_back(std::move(r));
    }
  }

  cbor_decref(&root);
  return doc;
}

inline auto build_cbor_int64(std::int64_t val) -> cbor_item_t* {
  if (val >= 0) {
    return cbor_build_uint64(static_cast<std::uint64_t>(val));
  }
  return cbor_build_negint64(static_cast<std::uint64_t>(-(val + 1)));
}

inline auto encode_libcbor(const PlainDoc& doc, std::vector<unsigned char>& out)
    -> std::size_t {
  cbor_item_t* root = cbor_new_definite_map(1);
  cbor_item_t* arr = cbor_new_definite_array(doc.records.size());
  for (const auto& r : doc.records) {
    cbor_item_t* rec = cbor_new_definite_map(6);
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("active")),
                            cbor_move(cbor_build_bool(r.active))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("count")),
                            cbor_move(build_cbor_int64(r.count))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("id")),
                            cbor_move(cbor_build_uint64(r.id))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("name")),
                            cbor_move(cbor_build_stringn(r.name.data(),
                                                         r.name.size()))})) {
      std::abort();
    }
    if (!cbor_map_add(rec, {cbor_move(cbor_build_string("ratio")),
                            cbor_move(cbor_build_float8(r.ratio))})) {
      std::abort();
    }
    cbor_item_t* scores = cbor_new_definite_array(r.scores.size());
    for (auto s : r.scores) {
      if (!cbor_array_push(scores, cbor_move(build_cbor_int64(s)))) {
        std::abort();
      }
    }
    if (!cbor_map_add(
            rec, {cbor_move(cbor_build_string("scores")), cbor_move(scores)})) {
      std::abort();
    }
    if (!cbor_array_push(arr, cbor_move(rec))) {
      std::abort();
    }
  }
  if (!cbor_map_add(root,
                    {cbor_move(cbor_build_string("records")), cbor_move(arr)})) {
    std::abort();
  }

  std::size_t len = cbor_serialize(root, out.data(), out.size());
  cbor_decref(&root);
  if (len == 0) std::abort();
  return len;
}

}  // namespace hosq_bench::typed_record_array
