#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

#include "generated/cases.hh"
#include "hosq/document.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/detail/validated_value.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;

template <class Reader, class Writer, class Schema>
auto run_roundtrip(std::string_view input) -> int {
  hosq::Document<Schema> doc;
  doc.assign(input);
  const auto err = hosq::parse<Reader>(doc);
  if (err) {
    std::cerr << "decode error: " << hosq::to_string(err.code) << ": "
              << err.detail << " (offset=" << err.offset << ")\n";
    return 2;
  }
  std::string out;
  if (auto error = hosq::dump<Writer>(*doc, out)) {
    std::cerr << "encode error: " << error.detail << "\n";
    return 3;
  }
  std::cout.write(out.data(), static_cast<std::streamsize>(out.size()));
  return 0;
}

template <class Reader>
auto run_validate(std::string_view input) -> int {
  Reader reader;
  typename Reader::state_type state{};
  reader.reset(state, input);
  if (reader.next_token(state)) {
    if constexpr (std::same_as<Reader, json::FastReader<>>) {
      if (json::detail::validate_value<false>(reader, state, [](auto&, auto) {}))
        (void)reader.next_token(state);
    } else {
      while (reader.current_token(state).type != TokenType::End &&
             reader.next_token(state)) {
      }
    }
    if (!reader.error(state) &&
        reader.current_token(state).type == TokenType::End)
      return 0;
  }
  const auto err = reader.error(state);
  if (err) {
    std::cerr << "validate error: " << err.detail << " (offset=" << err.offset
              << ")\n";
  }
  return 2;
}

auto dispatch_validate(std::string_view fmt, std::string_view input) -> int {
  if (fmt == "json") return run_validate<json::FastReader<>>(input);
  if (fmt == "toml") return run_validate<toml::Reader<>>(input);
  if (fmt == "msgpack") return run_validate<msgpack::Reader<>>(input);
  if (fmt == "bson") return run_validate<bson::Reader<>>(input);
  if (fmt == "cbor") return run_validate<cbor::Reader<>>(input);
  if (fmt == "flexbuffers") return run_validate<flexbuffers::Reader<>>(input);
  if (fmt == "yaml") return run_validate<yaml::Reader<>>(input);
  std::cerr << "unknown format: " << fmt << "\n";
  return 1;
}

template <class Schema>
auto dispatch_format(std::string_view fmt, std::string_view input) -> int {
#ifdef HOSQ_MATRIX_FORMAT
  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "json")
#endif
    if (fmt == "json")
      return run_roundtrip<json::FastReader<>, json::CompactWriter<>, Schema>(
          input);
#ifdef HOSQ_MATRIX_FORMAT
  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "toml")
#endif
    if (fmt == "toml")
      return run_roundtrip<toml::Reader<>, toml::Writer<>, Schema>(input);
#ifdef HOSQ_MATRIX_FORMAT
  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "msgpack")
#endif
    if (fmt == "msgpack")
      return run_roundtrip<msgpack::Reader<>, msgpack::Writer<>, Schema>(input);
#ifdef HOSQ_MATRIX_FORMAT
  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "bson")
#endif
    if (fmt == "bson")
      return run_roundtrip<bson::Reader<>, bson::Writer<>, Schema>(input);
#ifdef HOSQ_MATRIX_FORMAT
  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "cbor")
#endif
    if (fmt == "cbor")
      return run_roundtrip<cbor::Reader<>, cbor::Writer<>, Schema>(input);
#ifdef HOSQ_MATRIX_FORMAT
  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "flexbuffers")
#endif
    if (fmt == "flexbuffers")
      return run_roundtrip<flexbuffers::Reader<>, flexbuffers::Writer<>, Schema>(
          input);
#ifdef HOSQ_MATRIX_FORMAT
  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "yaml")
#endif
    if (fmt == "yaml")
      return run_roundtrip<yaml::Reader<>, yaml::Writer<>, Schema>(input);
  std::cerr << "unknown format: " << fmt << "\n";
  return 1;
}

}  // namespace

auto main(int argc, char** argv) -> int {
  if (argc != 3) {
    std::cerr << "usage: matrix_runner <format> <case_id>\n";
    return 1;
  }
  const std::string_view fmt(argv[1]);
  const std::string_view id(argv[2]);
  const std::string input{std::istreambuf_iterator<char>(std::cin),
                          std::istreambuf_iterator<char>()};
  if (id == "__validate__") return dispatch_validate(fmt, input);
  if (id == "__dom__") return dispatch_format<hosq::Dom>(fmt, input);
  return matrix_cases::visit(
      id, [&]<class Schema>() { return dispatch_format<Schema>(fmt, input); },
      [&]<class Reader>() { return run_validate<Reader>(input); });
}
