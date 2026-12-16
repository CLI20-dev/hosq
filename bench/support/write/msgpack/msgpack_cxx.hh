#pragma once

#include <cstddef>
#include <cstdint>
#include <msgpack.hpp>
#include <string_view>

#include "record.hh"

namespace hosq_bench::msgpack_bench {

inline auto encode_msgpack_cxx(const PlainDoc& doc, msgpack::sbuffer& buf)
    -> std::size_t {
  buf.clear();
  msgpack::packer<msgpack::sbuffer> pk(&buf);
  pk.pack_map(1);
  pk.pack(std::string_view("records"));
  pk.pack_array(static_cast<std::uint32_t>(doc.records.size()));
  for (const auto& r : doc.records) {
    pk.pack_map(7);
    pk.pack(std::string_view("active"));
    pk.pack(r.active);
    pk.pack(std::string_view("count"));
    pk.pack(r.count);
    pk.pack(std::string_view("id"));
    pk.pack(r.id);
    pk.pack(std::string_view("name"));
    pk.pack(r.name);
    pk.pack(std::string_view("ratio"));
    pk.pack_double(r.ratio);
    pk.pack(std::string_view("samples"));
    pk.pack_array(static_cast<std::uint32_t>(r.samples.size()));
    for (double sample : r.samples) pk.pack_double(sample);
    pk.pack(std::string_view("scores"));
    pk.pack_array(static_cast<std::uint32_t>(r.scores.size()));
    for (auto s : r.scores) pk.pack(s);
  }
  return buf.size();
}

struct MsgpackCxxWriter {
  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }

  static auto make_buffer() -> msgpack::sbuffer { return msgpack::sbuffer(0); }

  static void write_target(const PlainDoc& doc, msgpack::sbuffer& out) {
    encode_msgpack_cxx(doc, out);
  }

  static auto bytes(const msgpack::sbuffer& out) -> std::string_view {
    return {out.data(), out.size()};
  }
};

}  // namespace hosq_bench::msgpack_bench
