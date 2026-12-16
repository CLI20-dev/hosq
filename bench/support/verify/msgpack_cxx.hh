#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <msgpack.hpp>
#include <string>
#include <string_view>
#include <utility>

#include "record.hh"

namespace hosq_bench::msgpack_bench {

struct MsgpackCxxReader {
  static auto read_target(std::string_view wire) -> msgpack::object_handle {
    std::size_t consumed = 0;
    auto doc = msgpack::unpack(wire.data(), wire.size(), consumed);
    if (consumed != wire.size()) std::abort();
    return doc;
  }

  static auto records(const msgpack::object_handle& handle) -> PlainDoc {
    const auto& root = handle.get();
    if (root.type != msgpack::type::MAP) std::abort();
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
};

}  // namespace hosq_bench::msgpack_bench
