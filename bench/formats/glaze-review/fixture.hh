#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <string>
#include <vector>

#include "hosq/hosq.hh"

namespace review {
namespace t = hosq::types;
#if defined(HOSQ_REVIEW_INT64)
using Int = std::int64_t;
#else
using Int = std::int32_t;
#endif
using Integers = std::vector<Int>;

template <class A = Integers>
struct PlainRow {
  Int id;
  bool enabled;
  double value;
  std::string label;
  A readings;
};
template <class A = Integers>
struct Plain {
  std::string version;
  std::vector<PlainRow<A>> rows;
};
struct HosqRow {
  t::Try<t::Int<"id", Int>> id;
  t::Try<t::Bool<"enabled">> enabled;
  using Number = hosq::Elem<hosq::scan::scalar | hosq::decode::number<double> |
                                hosq::store::assign,
                            hosq::encode::value>;
  t::Try<t::Field<"value", Number>> value;
  t::Try<t::String<"label">> label;
  t::Try<t::Array<"readings", t::value::Int<Int>>> readings;
};
struct HosqDoc {
  t::Try<t::String<"version">> version;
  using Items =
      hosq::Elem<hosq::scan::array |
                     hosq::decode::collect<hosq::scan::object |
                                           hosq::decode::to<HosqRow>> |
                     hosq::store::assign,
                 hosq::encode::value>;
  t::Try<hosq::Entry<hosq::Key<"rows">, Items>> rows;
};
auto to_hosq(const Plain<>& doc) -> HosqDoc {
  HosqDoc out;
  *out.version = doc.version;
  auto& rows = *out.rows;
  rows.reserve(doc.rows.size());
  for (const auto& r : doc.rows) {
    auto& row = rows.emplace_back();
    *row.id = r.id;
    *row.enabled = r.enabled;
    *row.value = r.value;
    *row.label = r.label;
    *row.readings = r.readings;
  }
  return out;
}
template <class A>
auto to_glaze(const Plain<>& doc) -> Plain<A> {
  if constexpr (std::same_as<A, Integers>) {
    return doc;
  } else {
    Plain<A> out{doc.version, {}};
    out.rows.reserve(doc.rows.size());
    for (const auto& r : doc.rows) {
      auto& row = out.rows.emplace_back(
          PlainRow<A>{r.id, r.enabled, r.value, r.label, {}});
      row.readings.assign(r.readings);
    }
    return out;
  }
}
template <class A>
auto matches(const Plain<A>& actual, const Plain<>& expected) -> bool {
  if (actual.version != expected.version ||
      actual.rows.size() != expected.rows.size())
    return false;
  for (std::size_t i = 0; i < expected.rows.size(); ++i) {
    const auto& a = actual.rows[i];
    const auto& e = expected.rows[i];
    if (a.id != e.id || a.enabled != e.enabled || a.value != e.value ||
        a.label != e.label ||
        !std::equal(a.readings.begin(), a.readings.end(), e.readings.begin(),
                    e.readings.end()))
      return false;
  }
  return true;
}
auto matches(const HosqDoc& actual, const Plain<>& expected) -> bool {
  if (*actual.version != expected.version ||
      actual.rows->size() != expected.rows.size())
    return false;
  for (std::size_t i = 0; i < expected.rows.size(); ++i) {
    const auto& a = (*actual.rows)[i];
    const auto& e = expected.rows[i];
    if (*a.id != e.id || *a.enabled != e.enabled || *a.value != e.value ||
        *a.label != e.label || !*a.readings ||
        a.readings->value() != e.readings)
      return false;
  }
  return true;
}
}  // namespace review
