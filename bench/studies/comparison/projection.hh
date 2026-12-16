#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "hosq/document.hh"
#include "hosq/hosq.hh"
#if __has_include("hosq/format/json/reader.hh")
#include "hosq/format/json/reader.hh"
#else
#include "hosq/json/reader.hh"
#endif

namespace id_only {

using HosqId = hosq::types::Uint64;

struct HosqRecord {
  hosq::Entry<hosq::Key<"id">, HosqId> id;
  hosq::Entry<
      hosq::Key<"payload">,
      hosq::Elem<hosq::scan::object | hosq::decode::skip, hosq::noop_encoder>>
      payload;
};

using HosqRoot = hosq::types::Array<hosq::Elem<
    hosq::scan::object | hosq::decode::to<HosqRecord> | hosq::store::assign,
    hosq::noop_encoder>>;

inline auto project(std::string_view input) -> std::uint64_t {
  hosq::Document<HosqRoot> root;
  root.assign(input);
  const auto result = hosq::parse<hosq::json::Reader<>>(root);
  if (!result.is_ok()) std::abort();

  std::uint64_t checksum{};
  for (const auto& row : root->value()) checksum += *row.id;
  return checksum;
}

}  // namespace id_only

namespace partial_fields {

using HosqString = hosq::types::String;
using HosqBool = hosq::types::Bool;

struct HosqPayload {
  hosq::Entry<hosq::Key<"name">, HosqString> name;
  hosq::Entry<hosq::Key<"count">, hosq::types::Uint64> count;
  hosq::Entry<hosq::Key<"ratio">, hosq::types::Float64> ratio;
  hosq::Entry<hosq::Key<"ok">, HosqBool> ok;
  hosq::Entry<
      hosq::Key<"none">,
      hosq::Elem<hosq::scan::scalar | hosq::decode::skip, hosq::noop_encoder>>
      none;
  hosq::Entry<
      hosq::Key<"values">,
      hosq::Elem<hosq::scan::array | hosq::decode::skip, hosq::noop_encoder>>
      values;
};

using HosqPayloadValue =
    hosq::Elem<hosq::scan::object | hosq::decode::to<HosqPayload> |
                   hosq::store::assign,
               hosq::noop_encoder>;

struct HosqRecord {
  hosq::Entry<hosq::Key<"id">, hosq::types::Uint64> id;
  hosq::Entry<hosq::Key<"payload">, HosqPayloadValue> payload;
};

using HosqRoot = hosq::types::Array<hosq::Elem<
    hosq::scan::object | hosq::decode::to<HosqRecord> | hosq::store::assign,
    hosq::noop_encoder>>;

inline auto project(std::string_view input) -> std::array<std::uint64_t, 4> {
  hosq::Document<HosqRoot> root;
  root.assign(input);
  const auto result = hosq::parse<hosq::json::Reader<>>(root);
  if (!result.is_ok()) std::abort();

  std::array<std::uint64_t, 4> checksum{};
  for (const auto& row : root->value()) {
    const auto& payload = *row.payload;
    checksum[0] += *row.id + *payload.count;
    checksum[1] += std::bit_cast<std::uint64_t>(*payload.ratio);
    checksum[2] += payload.name->size();
    checksum[3] += *payload.ok;
  }
  return checksum;
}

}  // namespace partial_fields

namespace all_fields {

using HosqString = hosq::types::String;
using HosqBool = hosq::types::Bool;
using HosqNull = hosq::types::Null;
using HosqValues = hosq::types::Array<hosq::types::Uint64>;

struct HosqPayload {
  hosq::Entry<hosq::Key<"name">, HosqString> name;
  hosq::Entry<hosq::Key<"count">, hosq::types::Uint64> count;
  hosq::Entry<hosq::Key<"ratio">, hosq::types::Float64> ratio;
  hosq::Entry<hosq::Key<"ok">, HosqBool> ok;
  hosq::Entry<hosq::Key<"none">, HosqNull> none;
  hosq::Entry<hosq::Key<"values">, HosqValues> values;
};

using HosqPayloadValue =
    hosq::Elem<hosq::scan::object | hosq::decode::to<HosqPayload> |
                   hosq::store::assign,
               hosq::noop_encoder>;

struct HosqRecord {
  hosq::Entry<hosq::Key<"id">, hosq::types::Uint64> id;
  hosq::Entry<hosq::Key<"payload">, HosqPayloadValue> payload;
};

using HosqRoot = hosq::types::Array<hosq::Elem<
    hosq::scan::object | hosq::decode::to<HosqRecord> | hosq::store::assign,
    hosq::noop_encoder>>;

inline auto project(std::string_view input) -> std::array<std::uint64_t, 4> {
  hosq::Document<HosqRoot> root;
  root.assign(input);
  const auto result = hosq::parse<hosq::json::Reader<>>(root);
  if (!result.is_ok()) std::abort();

  std::array<std::uint64_t, 4> checksum{};
  for (const auto& row : root->value()) {
    const auto& payload = *row.payload;
    checksum[0] += *row.id + *payload.count;
    if (payload.values->size() != 4) std::abort();
    for (const auto value : *payload.values) checksum[0] += value;
    checksum[1] += std::bit_cast<std::uint64_t>(*payload.ratio);
    checksum[2] += payload.name->size();
    checksum[3] += *payload.ok;
  }
  return checksum;
}

}  // namespace all_fields
