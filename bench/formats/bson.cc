#include <glaze/bson.hpp>

#include "bson_read_cases.hh"
#include "glaze.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "suite.hh"
#include "verify/libbson.hh"
#include "write/bson/libbson.hh"

namespace hosq_bench {

using Reference = bson_bench::LibbsonReader;
using ReferenceWriter = bson_bench::LibbsonWriter;
using Typed = HosqCodec<hosq::bson::Reader<>, hosq::bson::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::bson::Reader<>, hosq::bson::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::BSON, PlainDoc>;

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "bson", read_bson::cases, [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<ReferenceWriter, Reference>(input, "libbson");
      });
}
