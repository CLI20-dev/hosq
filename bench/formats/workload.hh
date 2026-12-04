#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "hosq/hosq.hh"

namespace hosq_bench {

namespace t = hosq::types;
namespace v = hosq::types::value;

struct HosqRecord {
  t::Bool<"active"> active;
  t::Int64<"count"> count;
  t::Uint64<"id"> id;
  t::String<"name"> name;
  t::Float64<"ratio"> ratio;
  t::Array<"samples", v::Float64> samples;
  t::Array<"scores", v::Int64> scores;
};

struct HosqDoc {
  t::Array<"records",
           hosq::Elem<hosq::scan::object | hosq::decode::to<HosqRecord> |
                          hosq::store::assign,
                      hosq::encode::value>>
      records;
};

struct PlainRecord {
  std::uint64_t id = 0;
  std::string name;
  std::int64_t count = 0;
  double ratio = 0.0;
  bool active = false;
  std::vector<std::int64_t> scores;
  std::vector<double> samples;
};

struct PlainDoc {
  std::vector<PlainRecord> records;
};

inline constexpr std::size_t kRecordCount = 512;

inline auto make_plain_doc(std::size_t count = kRecordCount) -> PlainDoc {
  PlainDoc doc;
  doc.records.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    PlainRecord r;
    r.id = 100000ULL + i * 17ULL;
    r.name = "record-" + std::to_string(i);
    r.count = static_cast<std::int64_t>(i) * 3 - 500;
    r.ratio = (static_cast<double>(i % 251) - 125.5) / 7.0;
    r.active = (i % 3) != 0;
    r.scores = {
        static_cast<std::int64_t>(i),
        static_cast<std::int64_t>(i * 2 - 10),
        static_cast<std::int64_t>(i * 3 + 7),
        static_cast<std::int64_t>(i * 4 - 100),
    };
    r.samples.reserve(5);
    for (std::size_t j = 0; j < 3 + i % 3; ++j) {
      const auto mantissa = (static_cast<double>((i * 17 + j * 49) % 997) -
                             498.5) / 17.0;
      const auto exponent = static_cast<int>((i + j * 5) % 33) - 16;
      r.samples.push_back(std::ldexp(mantissa, exponent));
    }
    doc.records.push_back(std::move(r));
  }
  return doc;
}

inline auto make_hosq_doc(const PlainDoc& plain) -> HosqDoc {
  HosqDoc doc;
  auto& out = (*doc.records).emplace();
  out.reserve(plain.records.size());
  for (const auto& r : plain.records) {
    HosqRecord hr;
    *hr.id = r.id;
    *hr.name = r.name;
    *hr.count = r.count;
    *hr.ratio = r.ratio;
    *hr.active = r.active;
    *hr.samples = r.samples;
    *hr.scores = r.scores;
    out.push_back(std::move(hr));
  }
  return doc;
}

inline auto checksum(const PlainDoc& doc) -> std::uint64_t {
  std::uint64_t acc = 0;
  for (const auto& r : doc.records) {
    acc += r.id;
    acc += static_cast<std::uint64_t>(r.count);
    acc += r.name.size() * 31ULL;
    acc += static_cast<std::uint64_t>(r.ratio * 4.0);
    acc += r.active ? 1ULL : 0ULL;
    for (auto s : r.scores) acc += static_cast<std::uint64_t>(s);
  }
  return acc;
}

inline auto checksum(const HosqDoc& doc) -> std::uint64_t {
  std::uint64_t acc = 0;
  for (const auto& r : (*doc.records).value()) {
    acc += (*r.id).value();
    acc += static_cast<std::uint64_t>((*r.count).value());
    acc += (*r.name).value().size() * 31ULL;
    acc += static_cast<std::uint64_t>((*r.ratio).value() * 4.0);
    acc += (*r.active).value() ? 1ULL : 0ULL;
    for (auto s : (*r.scores).value()) acc += static_cast<std::uint64_t>(s);
  }
  return acc;
}

inline void require_checksum(const char* label, std::uint64_t got,
                             std::uint64_t expected) {
  if (got != expected) {
    std::cerr << "Checksum mismatch in " << label << ": got=" << got
              << " expected=" << expected << "\n";
    std::abort();
  }
}

template <class Writer>
auto encode_fixture(const HosqDoc& doc) -> std::string {
  std::string wire;
  Writer writer(wire);
  if (!hosq::encode_into(doc, writer)) {
    std::cerr << "Fixture encode failed: " << writer.error().detail << "\n";
    std::abort();
  }
  return wire;
}

}  // namespace hosq_bench
