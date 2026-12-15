#include "workloads/native/msgpack.hh"

#include <glaze/msgpack.hpp>

#include "glaze.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "msgpack_read_cases.hh"
#include "suite.hh"
#include "verify/msgpack_cxx.hh"
#include "workloads/glaze.hh"
#include "workloads/schemas.hh"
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

using TrustedReader =
    hosq::msgpack::Reader<hosq::msgpack::disable<hosq::msgpack::check_utf8>>;

using TrustedWriter =
    hosq::msgpack::Writer<hosq::msgpack::disable<hosq::msgpack::check_utf8>>;

namespace workloads {

template <class Fields, class Plain>
void register_case(const std::string& name, std::optional<std::uint32_t> seed) {
  using R = hosq::msgpack::Reader<>;
  using W = hosq::msgpack::Writer<>;
  const auto input = load<W>(name, "msgpack", seed);
  measure_read<HosqModel<TrustedReader, W, Fields>>(input, name, "hosq-trusted");
  measure<HosqModel<R, W, Fields>, NativeMsgpack>(input, name, "hosq");
  measure_write<HosqModel<R, TrustedWriter, Fields>, NativeMsgpack>(
      input, name, "hosq-write-trusted");
  measure_read<HosqModel<TrustedReader, W, hosq::Dom>>(input, name,
                                                       "hosq-dom-trusted");
  measure<HosqModel<R, W, hosq::Dom>, NativeMsgpack>(input, name, "hosq-dom");
  measure_write<HosqModel<R, TrustedWriter, hosq::Dom>, NativeMsgpack>(
      input, name, "hosq-dom-write-trusted");
  measure<GlazeModel<glz::MSGPACK, Plain>, NativeMsgpack>(input, name, "glaze");
  measure<GlazeModel<glz::MSGPACK, glz::generic_u64>, NativeMsgpack>(
      input, name, "glaze-generic");
  measure<NativeMsgpack, NativeMsgpack>(input, name, "msgpack-cxx");
}

}  // namespace workloads

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "msgpack", read_msgpack::cases,
      [](const auto& input) {
        register_read<HosqCodec<TrustedReader, Typed::Writer, HosqDoc>,
                      Reference>(input, "hosq-trusted");
        register_read<HosqCodec<TrustedReader, Typed::Writer, hosq::Dom>,
                      Reference>(input, "hosq-dom-trusted");
        register_write<
            HosqCodec<hosq::msgpack::Reader<>, TrustedWriter, HosqDoc>,
            Reference>(input, "hosq-write-trusted");
        register_write<
            HosqCodec<hosq::msgpack::Reader<>, TrustedWriter, hosq::Dom>,
            Reference>(input, "hosq-dom-write-trusted");
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "msgpack-cxx");
      },
      [](std::optional<std::uint32_t> seed) {
        workloads::for_each_schema(
            [&]<class Fields, class Plain>(const char* name) {
              workloads::register_case<Fields, Plain>(name, seed);
            });
      });
}
