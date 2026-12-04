#pragma once

#include <msgpack.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "workload.hh"

namespace hosq_bench::typed_record_array {

inline auto decode_msgpack_cxx(std::string_view input) -> PlainDoc {
  const auto oh = msgpack::unpack(input.data(), input.size());
  const auto& root = oh.get();
  PlainDoc doc;
  const auto& map = root.via.map;
  for (std::uint32_t m = 0; m < map.size; ++m) {
    const auto key = map.ptr[m].key.as<std::string_view>();
    if (key != "records") continue;
    const auto& arr = map.ptr[m].val.via.array;
    doc.records.reserve(arr.size);
    for (std::uint32_t i = 0; i < arr.size; ++i) {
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
        else if (k == "scores") {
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
    pk.pack_map(6);
    pk.pack(std::string_view("active"));
    pk.pack(r.active);
    pk.pack(std::string_view("count"));
    pk.pack(r.count);
    pk.pack(std::string_view("id"));
    pk.pack(r.id);
    pk.pack(std::string_view("name"));
    pk.pack(r.name);
    pk.pack(std::string_view("ratio"));
    pk.pack(r.ratio);
    pk.pack(std::string_view("scores"));
    pk.pack_array(static_cast<std::uint32_t>(r.scores.size()));
    for (auto s : r.scores) pk.pack(s);
  }
  return buf.size();
}

}  // namespace hosq_bench::typed_record_array
