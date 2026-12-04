#pragma once

#include <flatbuffers/flexbuffers.h>

#include <cstdint>
#include <string_view>
#include <utility>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_flatbuffers(std::string_view wire) -> PlainDoc {
  auto root =
      flexbuffers::GetRoot(reinterpret_cast<const std::uint8_t*>(wire.data()),
                           wire.size())
          .AsMap();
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

}  // namespace hosq_bench::typed_record_array
