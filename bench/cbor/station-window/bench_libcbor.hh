#pragma once

#include <cbor.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "consume.hh"
#include "verify/cbor_arrays.hh"

namespace hosq_bench::cbor_cases::station_window {

using CborDocument = std::unique_ptr<cbor_item_t, decltype(&cbor_intermediate_decref)>;

struct NativeCbor {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      cbor_load_result result{};
      CborDocument doc(
          cbor_load(reinterpret_cast<const unsigned char*>(wire.data()), wire.size(), &result),
          &cbor_intermediate_decref);
      if (!doc || result.error.code != CBOR_ERR_NONE || result.read != wire.size()) std::abort();
      consume(state, doc);
    }
  }

  struct Buffer {
    std::unique_ptr<unsigned char, decltype(&std::free)> data{nullptr, &std::free};
    std::size_t size = 0;

    operator std::string_view() const { return {reinterpret_cast<const char*>(data.get()), size}; }
  };

  static void write_target(auto& state, const CborDocument& doc) {
    for (auto _ : state) {
      Buffer out{};
      unsigned char* raw = nullptr;
      std::size_t allocated = 0;
      out.size = cbor_serialize_alloc(doc.get(), &raw, &allocated);
      if (!out.size) throw std::runtime_error("libcbor serialization failed");
      out.data.reset(raw);
      consume(state, std::string_view(out));
    }
  }

  static auto to_json(const CborDocument& doc) {
    nlohmann::json result;
    std::array once{[&](std::string_view output) {
      result =
          nlohmann::json::from_cbor(output, true, true, nlohmann::json::cbor_tag_handler_t::store);
      cbor_bench::expand_arrays(result);
    }};
    write_target(once, doc);
    return result;
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> CborDocument {
    cbor_load_result result{};
    CborDocument doc(
        cbor_load(reinterpret_cast<const unsigned char*>(wire.data()), wire.size(), &result),
        &cbor_intermediate_decref);
    if (!doc || result.error.code != CBOR_ERR_NONE || result.read != wire.size()) std::abort();
    return doc;
  }
};

}  // namespace hosq_bench::cbor_cases::station_window
