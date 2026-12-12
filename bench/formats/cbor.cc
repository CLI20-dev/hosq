#include "workloads/native/cbor.hh"

#include <glaze/cbor.hpp>

#include "cbor_read_cases.hh"
#include "glaze.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "suite.hh"
#include "verify/libcbor.hh"
#include "workloads/glaze.hh"
#include "workloads/schemas.hh"
#include "write/cbor/glaze_arrays.hh"
#include "write/cbor/libcbor.hh"

namespace hosq_bench {

using Reference = cbor_bench::LibcborReader;
using ReferenceWriter = cbor_bench::LibcborWriter;
using Typed = HosqCodec<hosq::cbor::Reader<>, hosq::cbor::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::cbor::Reader<>, hosq::cbor::Writer<>, hosq::Dom<>>;

struct GlazeTyped : GlazeCodec<glz::CBOR, PlainDoc> {
  static auto prepare(const PlainDoc& p) {
    return cbor_bench::to_ordinary_cbor_doc(p);
  }
};

using Generic = GlazeCodec<glz::CBOR, glz::generic_u64>;

namespace workloads {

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

template <class Fields, class Plain>
void register_case(const std::string& name, std::optional<std::uint32_t> seed) {
  using R = hosq::cbor::Reader<>;
  using W = hosq::cbor::Writer<>;
  const auto input = load<W>(name, "cbor", seed);
  measure<HosqModel<R, W, Fields>, NativeCbor>(input, name, "hosq");
  measure<HosqModel<R, W, hosq::Dom<>>, NativeCbor>(input, name, "hosq-dom");
  measure<CborGlaze<Plain>, NativeCbor>(input, name, "glaze");
  measure<GlazeModel<glz::CBOR, glz::generic_u64>, NativeCbor>(input, name,
                                                               "glaze-generic");
  measure<NativeCbor, NativeCbor>(input, name, "libcbor");
}

}  // namespace workloads

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "cbor", read_cbor::cases,
      [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "libcbor");
      },
      [](std::optional<std::uint32_t> seed) {
        workloads::for_each_schema(
            [&]<class Fields, class Plain>(const char* name) {
              workloads::register_case<Fields, Plain>(name, seed);
            });
      });
}
