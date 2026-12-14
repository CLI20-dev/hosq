#include "workloads/native/bson.hh"

#include <glaze/bson.hpp>

#include "bson_read_cases.hh"
#include "glaze.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "suite.hh"
#include "verify/libbson.hh"
#include "workloads/glaze.hh"
#include "workloads/schemas.hh"
#include "write/bson/libbson.hh"

namespace hosq_bench {

using Reference = bson_bench::LibbsonReader;
using ReferenceWriter = bson_bench::LibbsonWriter;
using Typed = HosqCodec<hosq::bson::Reader<>, hosq::bson::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::bson::Reader<>, hosq::bson::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::BSON, PlainDoc>;

using TrustedReader =
    hosq::bson::Reader<hosq::bson::disable<hosq::bson::check_utf8>>;

using TrustedWriter =
    hosq::bson::Writer<hosq::bson::disable<hosq::bson::check_utf8>>;

namespace workloads {

// BSON_VALIDATE_NONE still checks keys. Include string values for the DOM
// comparison, while allowing embedded NULs in length-prefixed UTF-8 values.
struct Utf8Bson : NativeBson {
  static auto read(std::string_view wire) -> bson_bench::BsonView {
    return bson_bench::BsonView(wire, true);
  }
};

template <class Fields, class Plain>
void register_case(const std::string& name, std::optional<std::uint32_t> seed) {
  using R = hosq::bson::Reader<>;
  using W = hosq::bson::Writer<>;
  const auto input = load<W>(name, "bson", seed);
  measure_read<HosqModel<TrustedReader, W, Fields>>(input, name, "hosq-trusted");
  measure<HosqModel<R, W, Fields>, NativeBson>(input, name, "hosq");
  measure_write<HosqModel<R, TrustedWriter, Fields>, NativeBson>(
      input, name, "hosq-write-trusted");
  measure_write<HosqModel<R, TrustedWriter, hosq::Dom>, NativeBson>(
      input, name, "hosq-dom-write-trusted");
  measure<HosqModel<R, W, hosq::Dom>, NativeBson>(input, name, "hosq-dom");
  measure<GlazeModel<glz::BSON, Plain>, NativeBson>(input, name, "glaze");
  measure_read<Utf8Bson>(input, name, "libbson-utf8");
  measure<NativeBson, NativeBson>(input, name, "libbson");
}

}  // namespace workloads

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "bson", read_bson::cases,
      [](const auto& input) {
        register_read<HosqCodec<TrustedReader, Typed::Writer, HosqDoc>,
                      Reference>(input, "hosq-trusted");
        register_read<workloads::Utf8Bson, workloads::Utf8Bson>(input,
                                                                "libbson-utf8");
        register_write<HosqCodec<hosq::bson::Reader<>, TrustedWriter, HosqDoc>,
                       Reference>(input, "hosq-write-trusted");
        register_write<HosqCodec<hosq::bson::Reader<>, TrustedWriter, hosq::Dom>,
                       Reference>(input, "hosq-dom-write-trusted");
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<ReferenceWriter, Reference>(input, "libbson");
      },
      [](std::optional<std::uint32_t> seed) {
        workloads::for_each_schema(
            [&]<class Fields, class Plain>(const char* name) {
              workloads::register_case<Fields, Plain>(name, seed);
            });
      });
}
