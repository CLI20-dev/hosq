#include <glaze/cbor.hpp>

#include "cbor_read_cases.hh"
#include "glaze.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "suite.hh"
#include "verify/libcbor.hh"
#include "write/cbor/glaze_arrays.hh"
#include "write/cbor/libcbor.hh"

namespace hosq_bench {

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

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "cbor", read_cbor::cases, [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "libcbor");
      });
}
