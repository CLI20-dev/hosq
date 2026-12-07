#include <glaze/json.hpp>

#include "glaze.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "json_read_cases.hh"
#include "suite.hh"
#include "verify/nlohmann.hh"
#include "write/json/nlohmann.hh"

namespace hosq_bench {

using Reference = json_bench::NlohmannReader;
using ReferenceWriter = json_bench::NlohmannWriter;
using Typed = HosqCodec<hosq::json::Reader<>, hosq::json::Writer<>, HosqDoc>;
using Dom = HosqCodec<hosq::json::Reader<>, hosq::json::Writer<>, hosq::Dom>;
using GlazeTyped = GlazeCodec<glz::JSON, PlainDoc>;
using Generic = GlazeCodec<glz::JSON, glz::generic_u64>;

}  // namespace hosq_bench

int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite<typename Typed::Writer, Reference>(
      argc, argv, "json", read_json::cases, [](const auto& input) {
        register_write<Typed, Reference>(input, "hosq");
        register_write<Dom, Reference>(input, "hosq-dom");
        register_write<GlazeTyped, Reference>(input, "glaze");
        register_write<Generic, Reference>(input, "glaze-generic");
        register_write<ReferenceWriter, Reference>(input, "nlohmann-json");
      });
}
