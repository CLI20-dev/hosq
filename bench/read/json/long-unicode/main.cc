#include "glaze.hh"
#include "hosq.hh"
#include "nlohmann.hh"
#include "suite.hh"
#include "yyjson.hh"

namespace hosq_bench::read_json::long_unicode {

void register_reads(const Input& input) {
  register_read<HosqReader<HosqDocument>, NativeReader>(input, "hosq");
  register_read<HosqReader<hosq::Dom<>>, NativeReader>(input, "hosq-dom");
  register_read<GlazeReader<GlazeDocument>, NativeReader>(input, "glaze");
  register_read<GlazeReader<glz::generic_u64>, NativeReader>(input,
                                                             "glaze-generic");
  register_read<YyjsonCodec, NativeReader>(input, "yyjson");
  register_read<NativeReader, NativeReader>(input, "nlohmann-json");
}

}  // namespace hosq_bench::read_json::long_unicode

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  using namespace hosq_bench::read_json::long_unicode;
  return hosq_bench::run_suite<hosq::json::Writer<>, NativeReader>(
      argc, argv, "json", {{"long-unicode", register_reads}});
}
#endif
