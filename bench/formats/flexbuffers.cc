#include "workloads/native/flexbuffers.hh"

#include "flexbuffers_read_cases.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "suite.hh"
#include "verify/flatbuffers.hh"
#include "workloads/schemas.hh"
#include "write/flexbuffers/flatbuffers.hh"

namespace hosq_bench {

using Reference = flexbuffers_bench::FlatBuffersReader;
using ReferenceWriter = flexbuffers_bench::FlatBuffersWriter;
using Typed =
    HosqCodec<hosq::flexbuffers::Reader<>, hosq::flexbuffers::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::flexbuffers::Reader<>, hosq::flexbuffers::Writer<>,
                      hosq::Dom>;

using TrustedReader = hosq::flexbuffers::Reader<
    hosq::flexbuffers::disable<hosq::flexbuffers::check_utf8>>;

using TrustedWriter = hosq::flexbuffers::Writer<
    hosq::flexbuffers::disable<hosq::flexbuffers::check_utf8>>;

namespace workloads {

template <class Fields, class Plain>
void register_case(const std::string& name, std::optional<std::uint32_t> seed) {
  using R = hosq::flexbuffers::Reader<>;
  using W = hosq::flexbuffers::Writer<>;
  const auto input = load<W>(name, "flexbuffers", seed);
  measure_write<HosqModel<R, TrustedWriter, Fields>, NativeFlex>(
      input, name, "hosq-write-trusted");
  measure<HosqModel<R, W, Fields>, NativeFlex>(input, name, "hosq");
  measure_read<HosqModel<TrustedReader, W, hosq::Dom>>(input, name,
                                                       "hosq-dom-trusted");
  measure_write<HosqModel<R, TrustedWriter, hosq::Dom>, NativeFlex>(
      input, name, "hosq-dom-write-trusted");
  measure<HosqModel<R, W, hosq::Dom>, NativeFlex>(input, name, "hosq-dom");
  measure<NativeFlex, NativeFlex>(input, name, "flatbuffers");
}

}  // namespace workloads

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "flexbuffers", read_flexbuffers::cases,
      [](const auto& input) {
        register_read<HosqCodec<TrustedReader, Typed::Writer, hosq::Dom>,
                      Reference>(input, "hosq-dom-trusted");
        register_write<
            HosqCodec<hosq::flexbuffers::Reader<>, TrustedWriter, HosqDoc>,
            Reference>(input, "hosq-write-trusted");
        register_write<
            HosqCodec<hosq::flexbuffers::Reader<>, TrustedWriter, hosq::Dom>,
            Reference>(input, "hosq-dom-write-trusted");
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<ReferenceWriter, Reference>(input, "flatbuffers");
      },
      [](std::optional<std::uint32_t> seed) {
        workloads::for_each_schema(
            [&]<class Fields, class Plain>(const char* name) {
              workloads::register_case<Fields, Plain>(name, seed);
            });
      });
}
