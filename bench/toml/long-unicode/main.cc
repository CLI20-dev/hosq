#include "bench_glaze.hh"
#include "bench_hosq.hh"
#include "bench_tomlplusplus.hh"
#include "case.hh"
#include "workloads/load_profile.hh"

namespace hosq_bench::toml_cases::long_unicode {

void register_case(InputOrder order) {
  const std::string name = "long-unicode";
  const auto input = workloads::load_profile<HosqTyped::Writer, NativeToml>(name, "toml", order);
  Case<NativeToml> suite{name, input};

  suite.read<HosqTyped>("hosq");
  suite.read<TypedReadWithoutUtf8Check>("hosq-trusted");
  suite.read<HosqDom>("hosq-dom");
  suite.read<DomReadWithoutUtf8Check>("hosq-dom-trusted");
  suite.read<GlazeTyped>("glaze");
  suite.read<GlazeGeneric>("glaze-generic");
  suite.read<NativeToml>("toml++");
  suite.write<TypedWriteWithoutUtf8Check>("hosq-write-trusted");
  suite.write<DomWriteWithoutUtf8Check>("hosq-dom-write-trusted");
  suite.write<HosqTyped>("hosq");
  suite.write<HosqDom>("hosq-dom");
  suite.write<GlazeTyped>("glaze");
  suite.write<GlazeGeneric>("glaze-generic");
  suite.write<NativeToml, NativeToml::read_for_output>("toml++");
}

}  // namespace hosq_bench::toml_cases::long_unicode

#ifndef HOSQ_BENCH_COMBINED
int main(int argc, char** argv) {
  return hosq_bench::run_suite(argc, argv, {hosq_bench::toml_cases::long_unicode::register_case});
}
#endif
