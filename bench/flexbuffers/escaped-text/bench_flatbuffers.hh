#pragma once

#include <flatbuffers/flexbuffers.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "consume.hh"
#include "verify/flatbuffers_records.hh"

namespace hosq_bench::flexbuffers_cases::escaped_text {

struct NativeFlex : flexbuffers_bench::RecordCheck {
  static void read_target(auto& state, std::string_view wire) {
    for (auto _ : state) {
      const auto* data = reinterpret_cast<const std::uint8_t*>(wire.data());
      if (!flexbuffers::VerifyBuffer(data, wire.size())) {
        std::cerr << "FlatBuffers FlexBuffers verification failed\n";
        std::abort();
      }
      auto result = flexbuffers::GetRoot(data, wire.size());
      consume(state, result);
    }
  }

  struct Buffer {
    flexbuffers::Builder builder{0};

    operator std::string_view() const {
      const auto& buffer = builder.GetBuffer();
      return {reinterpret_cast<const char*>(buffer.data()), buffer.size()};
    }
  };

  static void append(flexbuffers::Reference value, flexbuffers::Builder& out) {
    if (value.IsMap()) {
      auto map = value.AsMap();
      auto start = out.StartMap();
      for (size_t i = 0; i < map.size(); ++i) {
        out.Key(map.Keys()[i].AsKey());
        append(map.Values()[i], out);
      }
      out.EndMap(start);
    } else if (value.IsVector()) {
      auto vec = value.AsVector();
      auto start = out.StartVector();
      for (size_t i = 0; i < vec.size(); ++i) append(vec[i], out);
      out.EndVector(start, false, false);
    } else if (value.IsString())
      out.String(value.AsString());
    else if (value.IsBool())
      out.Bool(value.AsBool());
    else if (value.IsInt())
      out.Int(value.AsInt64());
    else if (value.IsUInt())
      out.UInt(value.AsUInt64());
    else if (value.IsFloat())
      out.Double(value.AsDouble());
    else
      throw std::runtime_error("unexpected FlexBuffers value");
  }

  static void write_target(auto& state, flexbuffers::Reference root) {
    for (auto _ : state) {
      Buffer out{};
      append(root, out.builder);
      out.builder.Finish();
      consume(state, std::string_view(out));
    }
  }

  // Prepare a model outside the timed loops.
  static auto read_model(std::string_view wire) -> flexbuffers::Reference {
    const auto* data = reinterpret_cast<const std::uint8_t*>(wire.data());
    if (!flexbuffers::VerifyBuffer(data, wire.size())) {
      std::cerr << "FlatBuffers FlexBuffers verification failed\n";
      std::abort();
    }
    return flexbuffers::GetRoot(data, wire.size());
  }
};

}  // namespace hosq_bench::flexbuffers_cases::escaped_text
