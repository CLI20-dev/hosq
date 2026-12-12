#include "glaze.hh"
#include "hosq.hh"
#include "msgpack_cxx.hh"
#include "suite.hh"

namespace hosq_bench::read_msgpack::long_escaped {

void register_reads(const Input& input) {
  register_read<HosqReader<HosqDocument>, NativeReader>(input, "hosq");
  register_read<HosqReader<hosq::Dom<>>, NativeReader>(input, "hosq-dom");
  register_read<GlazeReader<GlazeDocument>, NativeReader>(input, "glaze");
  register_read<GlazeReader<glz::generic_u64>, NativeReader>(input,
                                                             "glaze-generic");
  register_read<NativeReader, NativeReader>(input, "msgpack-cxx");
}

}  // namespace hosq_bench::read_msgpack::long_escaped

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  using namespace hosq_bench::read_msgpack::long_escaped;
  return hosq_bench::run_suite<hosq::msgpack::Writer<>, NativeReader>(
      argc, argv, "msgpack", {{"long-escaped", register_reads}});
}
#endif
