#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/dom.hh"
#include "hosq/json/fast_reader.hh"

namespace {

template <class Element>
auto encode_array(std::string_view input) -> std::optional<std::string> {
  hosq::types::value::Array<Element> array;
  if (hosq::decode_document_into<hosq::json::FastReader<>>(array, input))
    return std::nullopt;
  std::string output;
  hosq::json::CompactWriter writer(output);
  if (!hosq::encode_into(array, writer))
    throw std::runtime_error(std::string(writer.error().detail));
  return output;
}

}  // namespace

auto main(int argc, char** argv) -> int {
  for (int i = 1; i < argc; ++i) {
    const std::filesystem::path path(argv[i]);
    std::ifstream file(path, std::ios::binary);
    if (!file) {
      std::cerr << "Cannot open " << path << '\n';
      return 1;
    }
    const std::string input{std::istreambuf_iterator<char>(file), {}};
    hosq::json::DeferredDom<> deferred;
    hosq::json::GenericDom<> generic;
    const auto a = deferred.assign(input);
    const auto b = generic.assign(input);
    if (a.code != b.code || a.offset != b.offset) {
      std::cerr << "DOM diagnostics differ on " << path << '\n';
      return 1;
    }
    const auto name = path.filename().string();
    std::cout << name << '\t' << hosq::to_string(a.code) << '\t';
    if (a.is_ok() && name.starts_with("y_")) {
      auto output = encode_array<hosq::types::value::Int64>(input);
      if (!output) output = encode_array<hosq::types::value::Float64>(input);
      if (output) std::cout << *output;
    }
    std::cout << '\n';
  }
}
