#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"

namespace {

using StrictReader =
    hosq::json::Reader<hosq::json::enable<hosq::json::check_duplication>>;

template <class Element>
auto encode_array(std::string_view input) -> std::optional<std::string> {
  hosq::Document<hosq::types::Array<Element>> array;
  array.assign(input);
  if (hosq::parse<StrictReader>(array)) return std::nullopt;
  std::string output;
  hosq::json::CompactWriter writer(output);
  if (auto error = hosq::dump(*array, writer))
    throw std::runtime_error(std::string(error.detail));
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
    hosq::Elem<hosq::decode::dom | hosq::store::assign, hosq::encode::dom> dom;
    const auto a = hosq::detail::parse_value<StrictReader>(dom, input);
    const auto name = path.filename().string();
    std::cout << name << '\t' << hosq::to_string(a.code) << '\t';
    if (a.is_ok() && name.starts_with("y_")) {
      auto output = encode_array<hosq::types::Int64>(input);
      if (!output) output = encode_array<hosq::types::Float64>(input);
      if (output) std::cout << *output;
    }
    std::cout << '\n';
  }
}
