#pragma once

#include <concepts>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "suite.hh"

namespace hosq_bench {

template <class Writer, class Reference>
auto load_profile(const std::string& name, std::string_view format, Seed seed) {
  auto path = std::filesystem::path(HOSQ_BENCH_READ_DIR) / format / name /
              ("input." + std::string(format));
  auto wire = read_case_input(path);
  auto plain = Reference::records(Reference::read(wire));
  if (seed) wire = make_wire<Writer>(plain, *seed);
  record_wire_context(name, wire);
  return std::make_shared<const Input>(name, std::move(plain), std::move(wire));
}

template <class Codec, class Reference>
auto verify_read(const Input& input) -> bool {
  const auto sample = Codec::read(input.wire);
  if constexpr (std::same_as<Codec, Reference>) {
    return Reference::records(sample) == input.plain;
  } else if constexpr (std::same_as<decltype(sample), const PlainDoc>) {
    return sample == input.plain;
  } else if constexpr (requires { *sample->records; }) {
    return matches(*sample, input.plain);
  } else {
    auto output = Codec::make_buffer();
    Codec::write(sample, output);
    return Reference::records(Reference::read(Codec::bytes(output))) ==
           input.plain;
  }
}

}  // namespace hosq_bench
