#pragma once

#include "verify/flatbuffers.hh"
#include "workloads/run.hh"
#include "write/flexbuffers/flatbuffers.hh"

namespace hosq_bench::flexbuffers_cases::translation_map {

using namespace hosq_bench::workloads;

struct NativeFlex : flexbuffers_bench::FlatBuffersReader {
  using Writer = flexbuffers_bench::FlatBuffersWriter;

  static auto make_buffer() { return Writer::make_buffer(); }

  static auto bytes(const flexbuffers::Builder& out) {
    return Writer::bytes(out);
  }

  static auto semantic(flexbuffers::Reference value) -> nlohmann::json {
    if (value.IsMap()) {
      auto result = nlohmann::json::object();
      auto map = value.AsMap();
      for (size_t i = 0; i < map.size(); ++i)
        result[map.Keys()[i].AsKey()] = semantic(map.Values()[i]);
      return result;
    }
    if (value.IsVector()) {
      auto result = nlohmann::json::array();
      auto vec = value.AsVector();
      for (size_t i = 0; i < vec.size(); ++i) result.push_back(semantic(vec[i]));
      return result;
    }
    if (value.IsString()) return value.AsString().str();
    if (value.IsBool()) return value.AsBool();
    if (value.IsInt()) return value.AsInt64();
    if (value.IsUInt()) return value.AsUInt64();
    if (value.IsFloat()) return value.AsDouble();
    throw std::runtime_error("unexpected FlexBuffers value");
  }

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

  static void write_target(flexbuffers::Reference root,
                           flexbuffers::Builder& out) {
    append(root, out);
    out.Finish();
  }
};

}  // namespace hosq_bench::flexbuffers_cases::translation_map
