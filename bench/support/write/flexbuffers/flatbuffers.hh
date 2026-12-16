#pragma once

#include <flatbuffers/flexbuffers.h>

#include <cstddef>
#include <string_view>

#include "record.hh"

namespace hosq_bench::flexbuffers_bench {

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

struct FlatBuffersWriter {
  static auto prepare(const PlainDoc& plain) -> PlainDoc { return plain; }

  static auto make_buffer() -> flexbuffers::Builder {
    return flexbuffers::Builder(0);
  }

  static auto bytes(const flexbuffers::Builder& output) -> std::string_view {
    const auto& buffer = output.GetBuffer();
    return {reinterpret_cast<const char*>(buffer.data()), buffer.size()};
  }

  static void write_target(const PlainDoc& doc, flexbuffers::Builder& output) {
    encode_flatbuffers(doc, output);
  }
};

}  // namespace hosq_bench::flexbuffers_bench
