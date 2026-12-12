#include "glaze.hh"
#include "hosq.hh"
#include "suite.hh"
#include "tomlplusplus.hh"

namespace hosq_bench::read_toml::sparse_short {

void register_reads(const Input& input) {
  register_read<HosqReader<HosqDocument>, NativeReader>(input, "hosq");
  register_read<HosqReader<hosq::Dom<>>, NativeReader>(input, "hosq-dom");
  register_read<GlazeReader<GlazeDocument>, NativeReader>(input, "glaze");
  register_read<GlazeReader<glz::generic_u64>, NativeReader>(input,
                                                             "glaze-generic");
  register_read<NativeReader, NativeReader>(input, "toml++");
}

}  // namespace hosq_bench::read_toml::sparse_short

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  using namespace hosq_bench::read_toml::sparse_short;
  return hosq_bench::run_suite<hosq::toml::Writer<>, NativeReader>(
      argc, argv, "toml", {{"sparse-short", register_reads}});
}
#endif
