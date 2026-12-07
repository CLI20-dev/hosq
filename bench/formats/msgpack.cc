#include <glaze/msgpack.hpp>

#include "glaze.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "msgpack_read_cases.hh"
#include "suite.hh"
#include "verify/msgpack_cxx.hh"
#include "write/msgpack/msgpack_cxx.hh"

namespace hosq_bench {

using Reference = msgpack_bench::MsgpackCxxReader;
using ReferenceWriter = msgpack_bench::MsgpackCxxWriter;
using Typed =
    HosqCodec<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>, HosqDoc>;
using Dom =
    HosqCodec<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::MSGPACK, PlainDoc>;
using Generic = GlazeCodec<glz::MSGPACK, glz::generic_u64>;

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "msgpack", read_msgpack::cases, [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "msgpack-cxx");
      });
}
