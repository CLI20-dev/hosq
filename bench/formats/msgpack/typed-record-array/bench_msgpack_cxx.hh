#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <msgpack.hpp>
#include <string>
#include <string_view>
#include <utility>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_msgpack_cxx(std::string_view input) -> PlainDoc {
  std::size_t consumed = 0;
  const auto oh = msgpack::unpack(input.data(), input.size(), consumed);
  const auto& root = oh.get();
  if (consumed != input.size() || root.type != msgpack::type::MAP) std::abort();
  PlainDoc doc;
  const auto& map = root.via.map;
  for (std::uint32_t m = 0; m < map.size; ++m) {
    const auto key = map.ptr[m].key.as<std::string_view>();
    if (key != "records") continue;
    if (map.ptr[m].val.type != msgpack::type::ARRAY) std::abort();
    const auto& arr = map.ptr[m].val.via.array;
    doc.records.reserve(arr.size);
    for (std::uint32_t i = 0; i < arr.size; ++i) {
      if (arr.ptr[i].type != msgpack::type::MAP) std::abort();
      const auto& obj = arr.ptr[i].via.map;
      PlainRecord r;
      for (std::uint32_t j = 0; j < obj.size; ++j) {
        const auto k = obj.ptr[j].key.as<std::string_view>();
        const auto& v = obj.ptr[j].val;
        if (k == "id")
          r.id = v.as<std::uint64_t>();
        else if (k == "name")
          r.name = v.as<std::string>();
        else if (k == "count")
          r.count = v.as<std::int64_t>();
        else if (k == "ratio")
          r.ratio = v.as<double>();
        else if (k == "active")
          r.active = v.as<bool>();
        else if (k == "samples") {
          if (v.type != msgpack::type::ARRAY) std::abort();
          const auto& a = v.via.array;
          r.samples.reserve(a.size);
          for (std::uint32_t s = 0; s < a.size; ++s)
            r.samples.push_back(a.ptr[s].as<double>());
        } else if (k == "scores") {
          if (v.type != msgpack::type::ARRAY) std::abort();
          const auto& sa = v.via.array;
          r.scores.reserve(sa.size);
          for (std::uint32_t s = 0; s < sa.size; ++s)
            r.scores.push_back(sa.ptr[s].as<std::int64_t>());
        }
      }
      doc.records.push_back(std::move(r));
    }
  }
  return doc;
}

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

struct NativeReference {
  static constexpr bool supports_reserve = true;

  static auto prepare(const PlainDoc& doc) -> PlainDoc { return doc; }
  static auto read(std::string_view wire) -> PlainDoc {
    return decode_msgpack_cxx(wire);
  }
  static auto make_buffer(std::size_t reserve) -> msgpack::sbuffer {
    return msgpack::sbuffer(reserve);
  }
  static void write(const PlainDoc& doc, msgpack::sbuffer& out) {
    encode_msgpack_cxx(doc, out);
  }
  static auto bytes(const msgpack::sbuffer& out) -> std::string_view {
    return {out.data(), out.size()};
  }
};

}  // namespace hosq_bench::typed_record_array
