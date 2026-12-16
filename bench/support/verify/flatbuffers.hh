#pragma once

#include <flatbuffers/flexbuffers.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <utility>

#include "record.hh"

namespace hosq_bench::flexbuffers_bench {

struct FlatBuffersReader {
  static auto read_target(std::string_view wire) -> flexbuffers::Reference {
    const auto* data = reinterpret_cast<const std::uint8_t*>(wire.data());
    if (!flexbuffers::VerifyBuffer(data, wire.size())) {
      std::cerr << "FlatBuffers FlexBuffers verification failed\n";
      std::abort();
    }
    return flexbuffers::GetRoot(data, wire.size());
  }

  static auto records(const flexbuffers::Reference& root) -> PlainDoc {
    auto recs = root.AsMap()["records"].AsVector();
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
};

}  // namespace hosq_bench::flexbuffers_bench
