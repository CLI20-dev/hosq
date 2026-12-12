#include "glaze.hh"
#include "hosq.hh"
#include "rapidyaml.hh"
#include "suite.hh"

namespace hosq_bench::read_yaml::escaped_text {

void register_reads(const Input& input) {
  register_read<HosqReader<HosqDocument>, NativeReader>(input, "hosq");
  register_read<HosqReader<hosq::Dom<>>, NativeReader>(input, "hosq-dom");
  register_read<GlazeReader<GlazeDocument>, NativeReader>(input, "glaze");
  register_read<GlazeReader<glz::generic_u64>, NativeReader>(input,
                                                             "glaze-generic");
  register_read<NativeReader, NativeReader>(input, "rapidyaml");
}

}  // namespace hosq_bench::read_yaml::escaped_text

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  using namespace hosq_bench::read_yaml::escaped_text;
  return hosq_bench::run_suite<hosq::yaml::Writer<>, NativeReader>(
      argc, argv, "yaml", {{"escaped-text", register_reads}});
}
#endif
