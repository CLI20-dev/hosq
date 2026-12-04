#pragma once

#include <flatbuffers/flexbuffers.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <utility>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_flatbuffers(std::string_view wire) -> PlainDoc {
  const auto* data = reinterpret_cast<const std::uint8_t*>(wire.data());
  if (!flexbuffers::VerifyBuffer(data, wire.size())) {
    std::cerr << "FlatBuffers FlexBuffers verification failed\n";
    std::abort();
  }
  auto root = flexbuffers::GetRoot(data, wire.size()).AsMap();
  auto recs = root["records"].AsVector();
  PlainDoc out;
  const std::size_t n = recs.size();
  out.records.reserve(n);
  for (std::size_t i = 0; i < n; ++i) {
    auto m = recs[i].AsMap();
    PlainRecord r;
    r.id = m["id"].AsUInt64();
    auto sv = m["name"].AsString();
    r.name.assign(sv.c_str(), sv.length());
    r.count = m["count"].AsInt64();
    r.ratio = m["ratio"].AsDouble();
    r.active = m["active"].AsBool();
    auto samples = m["samples"].AsVector();
    const std::size_t dn = samples.size();
    r.samples.reserve(dn);
    for (std::size_t j = 0; j < dn; ++j) {
      r.samples.push_back(samples[j].AsDouble());
    }
    auto scores = m["scores"].AsVector();
    const std::size_t sn = scores.size();
    r.scores.reserve(sn);
    for (std::size_t j = 0; j < sn; ++j) {
      r.scores.push_back(scores[j].AsInt64());
    }
    out.records.push_back(std::move(r));
  }
  return out;
}

inline auto encode_flatbuffers(const PlainDoc& doc, flexbuffers::Builder& fbb)
    -> std::size_t {
  fbb.Clear();
  fbb.Map([&]() {
    fbb.Vector("records", [&]() {
      for (const auto& r : doc.records) {
        fbb.Map([&]() {
          fbb.Bool("active", r.active);
          fbb.Int("count", r.count);
          fbb.UInt("id", r.id);
          fbb.String("name", r.name);
          fbb.Double("ratio", r.ratio);
          fbb.Vector("samples", [&]() {
            for (double sample : r.samples) fbb.Double(sample);
          });
          fbb.Vector("scores", [&]() {
            for (auto s : r.scores) fbb.Int(s);
          });
        });
      }
    });
  });
  fbb.Finish();
  return fbb.GetSize();
}

struct FlatBuffers {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& plain) -> PlainDoc { return plain; }

  static auto read(std::string_view wire) -> PlainDoc {
    return decode_flatbuffers(wire);
  }

  static auto make_buffer(std::size_t reserve) -> flexbuffers::Builder {
    return flexbuffers::Builder(reserve);
  }

  static auto bytes(const flexbuffers::Builder& output) -> std::string_view {
    const auto& buffer = output.GetBuffer();
    return {reinterpret_cast<const char*>(buffer.data()), buffer.size()};
  }

  static void write(const PlainDoc& doc, flexbuffers::Builder& output) {
    encode_flatbuffers(doc, output);
  }
};

}  // namespace hosq_bench::typed_record_array
