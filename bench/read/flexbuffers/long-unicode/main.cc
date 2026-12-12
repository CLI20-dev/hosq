#include "flatbuffers.hh"
#include "hosq.hh"
#include "suite.hh"

namespace hosq_bench::read_flexbuffers::long_unicode {

void register_reads(const Input& input) {
  register_read<HosqReader<HosqDocument>, NativeReader>(input, "hosq");
  register_read<HosqReader<hosq::Dom<>>, NativeReader>(input, "hosq-dom");
  register_read<NativeReader, NativeReader>(input, "flatbuffers");
}

}  // namespace hosq_bench::read_flexbuffers::long_unicode

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  using namespace hosq_bench::read_flexbuffers::long_unicode;
  return hosq_bench::run_suite<hosq::flexbuffers::Writer<>, NativeReader>(
      argc, argv, "flexbuffers", {{"long-unicode", register_reads}});
}
#endif
