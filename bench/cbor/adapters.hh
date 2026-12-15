#pragma once

#include <glaze/cbor.hpp>

#include "glaze.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "suite.hh"
#include "verify/libcbor.hh"
#include "workloads/glaze.hh"
#include "workloads/native/cbor.hh"
#include "workloads/natural-earth.hh"
#include "workloads/station-window.hh"
#include "write/cbor/glaze_arrays.hh"
#include "write/cbor/libcbor.hh"

namespace hosq_bench::cbor_cases {

using Reference = cbor_bench::LibcborReader;
using ReferenceWriter = cbor_bench::LibcborWriter;
using Typed = HosqCodec<hosq::cbor::Reader<>, hosq::cbor::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::cbor::Reader<>, hosq::cbor::Writer<>, hosq::Dom>;

struct GlazeTyped : GlazeCodec<glz::CBOR, PlainDoc> {
  static auto prepare(const PlainDoc& p) {
    return cbor_bench::to_ordinary_cbor_doc(p);
  }
};

using Generic = GlazeCodec<glz::CBOR, glz::generic_u64>;

using TrustedReader =
    hosq::cbor::Reader<hosq::cbor::ParseOption().check_utf8(false)>;

using TrustedWriter =
    hosq::cbor::Writer<hosq::cbor::WriterOptions{.check_utf8 = false}>;

using namespace hosq_bench::workloads;

template <class Doc>
struct CborGlaze : GlazeModel<glz::CBOR, Doc> {};

template <>
struct CborGlaze<StationWindow> : GlazeModel<glz::CBOR, StationWindow> {
  static auto prepare(const DocumentInput& input) {
    const auto doc = read(input.wire);
    StationColumns<cbor_bench::OrdinaryCborArray> model{
        doc.station_code, doc.first_epoch_ms, doc.sample_period_ms, {}, {}, {}};
    model.celsius.assign(doc.celsius);
    model.pressure_pa.assign(doc.pressure_pa);
    model.quality_flags.assign(doc.quality_flags);
    return model;
  }
};

// As for StationWindow, expose ordinary arrays instead of RFC 8746 byte
// strings. Only the prepared write model changes, outside the timer.
template <>
struct CborGlaze<NaturalEarth> : GlazeModel<glz::CBOR, NaturalEarth> {
  static auto prepare(const DocumentInput& input) {
    const auto doc = read(input.wire);
    LandCollection<cbor_bench::OrdinaryCborArray<double>> model{
        doc.type, doc.name, doc.crs, {}, {}};
    model.bbox.assign(doc.bbox);
    for (const auto& feature : doc.features) {
      auto& out = model.features.emplace_back();
      out.type = feature.type;
      out.properties = feature.properties;
      out.bbox.assign(feature.bbox);
      out.geometry.type = feature.geometry.type;
      for (const auto& ring : feature.geometry.coordinates) {
        auto& points = out.geometry.coordinates.emplace_back();
        for (const auto& point : ring) points.emplace_back().assign(point);
      }
    }
    return model;
  }
};

}  // namespace hosq_bench::cbor_cases
