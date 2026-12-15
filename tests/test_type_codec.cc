#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/types.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;

auto octets(std::initializer_list<unsigned> bytes) -> std::string {
  std::string output;
  for (unsigned byte : bytes) output += static_cast<char>(byte);
  return output;
}

auto little(std::uint64_t value, unsigned size = 4) -> std::string {
  std::string output;
  for (unsigned i = 0; i < size; ++i)
    output += static_cast<char>(value >> (8 * i));
  return output;
}

auto document(unsigned marker, const std::string& payload) -> std::string {
  const auto body = static_cast<char>(marker) + std::string("b\0", 2) + payload;
  return little(body.size() + 5) + body + '\0';
}

template <class Value>
struct Document {
  Entry<Key<"b">, Value> b;
};

TEST(TypeCodec, BsonBinarySubtypesRoundTripAndOwnPayload) {
  for (unsigned subtype : {0u, 2u, 4u, 128u}) {
    const std::string payload("\0\xffz", 3);
    const auto binary = little(payload.size() + (subtype == 2 ? 4 : 0)) +
                        static_cast<char>(subtype) +
                        (subtype == 2 ? little(payload.size()) : std::string{}) +
                        payload;
    std::string input = document(5, binary);
    const std::string expected = input;
    Document<types::Bytes> decoded;
    ASSERT_TRUE(
        hosq::detail::decode_into<bson::Reader<>>(decoded, input).is_ok());
    const auto& bytes = *decoded.b;
    EXPECT_EQ(bytes.subtype, subtype);
    EXPECT_EQ(bytes.value, (std::vector<std::byte>{std::byte{0}, std::byte{255},
                                                   std::byte{'z'}}));
    input.assign(input.size(), 'x');
    std::string output;
    const auto writer_error = hosq::dump<bson::Writer<>>(decoded, output);
    ASSERT_FALSE(writer_error) << writer_error.detail;
    EXPECT_EQ(output, expected);
  }
}

TEST(TypeCodec, BytesDoNotLoseBsonSubtypeWhenEncodingMessagePack) {
  types::Bytes bytes;
  bytes.value().value = {std::byte{0}, std::byte{255}};
  bytes.value().subtype = 4;
  std::string output;
  const auto writer_error = hosq::dump<msgpack::Writer<>>(bytes, output);
  EXPECT_TRUE(writer_error);
  EXPECT_EQ(writer_error.code, ErrorCode::unsupported_type);
  EXPECT_TRUE(output.empty());

  bytes.value().subtype = 0;
  std::string generic;
  ASSERT_FALSE(hosq::dump<msgpack::Writer<>>(bytes, generic));
  EXPECT_EQ(generic, octets({0xc4, 2, 0, 255}));
  types::Bytes decoded;
  ASSERT_TRUE(
      hosq::detail::decode_into<msgpack::Reader<>>(decoded, generic).is_ok());
  EXPECT_EQ(decoded.value().value, bytes.value().value);
  EXPECT_EQ(decoded.value().subtype, 0);
}

TEST(TypeCodec, TextFormatsRejectBytes) {
  types::Bytes bytes;
  std::string json;
  const auto json_writer_error = hosq::dump<json::CompactWriter<>>(bytes, json);
  EXPECT_TRUE(json_writer_error);
  Document<types::Bytes> value;
  std::string toml;
  const auto toml_writer_error = hosq::dump<toml::Writer<>>(value, toml);
  EXPECT_TRUE(toml_writer_error);
  EXPECT_EQ(toml_writer_error.code, ErrorCode::unsupported_type);
}

TEST(TypeCodec, MessagePackSemanticTextRejectsInvalidUtf8) {
  for (const std::string& input :
       {octets({0xa2, 0xc0, 0xaf}), octets({0xa1, 0x80}),
        octets({0xa3, 0xed, 0xa0, 0x80}), octets({0xa1, 0xc3})}) {
    cursor_test::Text text;
    const auto text_error =
        hosq::detail::decode_into<msgpack::Reader<>>(text, input);
    EXPECT_EQ(text_error.code, ErrorCode::invalid_utf8);
    EXPECT_EQ(text_error.offset, 1);
    // The original borrowed string pipeline retains its established behavior.
    Elem<scan::scalar | decode::string_view | store::assign, encode::value>
        legacy;
    ASSERT_TRUE(
        hosq::detail::decode_into<msgpack::Reader<>>(legacy, input).is_ok());
    EXPECT_EQ(legacy.value(), std::string_view(input).substr(1));
  }
  const auto valid = octets({0xa2, 0xc3, 0xa9});
  cursor_test::Text text;
  ASSERT_TRUE(hosq::detail::decode_into<msgpack::Reader<>>(text, valid).is_ok());
  EXPECT_EQ(text.value(), "é");

  types::Bytes bytes;
  ASSERT_TRUE(hosq::detail::decode_into<msgpack::Reader<>>(
                  bytes, octets({0xc4, 2, 0xc0, 0xaf}))
                  .is_ok());
  EXPECT_EQ(bytes.value().value,
            (std::vector<std::byte>{std::byte{0xc0}, std::byte{0xaf}}));
}

TEST(TypeCodec, OpaqueBsonValuesAreNotBytesOrText) {
  for (const auto& [marker, payload] :
       std::vector<std::pair<unsigned, std::string>>{
           {7, std::string(12, 'x')},
           {9, little(0, 8)},
           {0x13, std::string(16, '\0')},
           {0x0d, little(2) + "x" + '\0'}}) {
    const auto input = document(marker, payload);
    Document<types::Bytes> bytes;
    Document<cursor_test::Text> text;
    EXPECT_FALSE(
        hosq::detail::decode_into<bson::Reader<>>(bytes, input).is_ok());
    EXPECT_FALSE(hosq::detail::decode_into<bson::Reader<>>(text, input).is_ok());
  }
}

TEST(TypeCodec, MessagePackExtensionsAndTomlDatetimeAreNotCommonScalars) {
  const auto extension = octets({0xd4, 1, 42});
  types::Bytes bytes;
  cursor_test::Text text;
  EXPECT_FALSE(
      hosq::detail::decode_into<msgpack::Reader<>>(bytes, extension).is_ok());
  EXPECT_FALSE(
      hosq::detail::decode_into<msgpack::Reader<>>(text, extension).is_ok());
  Document<types::Bytes> date_bytes;
  Document<cursor_test::Text> date_text;
  EXPECT_FALSE(
      hosq::detail::decode_into<toml::Reader<>>(date_bytes, "b=1979-05-27")
          .is_ok());
  EXPECT_FALSE(
      hosq::detail::decode_into<toml::Reader<>>(date_text, "b=1979-05-27")
          .is_ok());
}

TEST(TypeCodec, TomlTextResolvesStringsAcrossFormats) {
  for (const auto& [literal, expected] :
       std::vector<std::pair<std::string, std::string>>{
           {"'a\\nb'", "a\\nb"},
           {R"("a\nb")", "a\nb"},
           {"'''\na\nb'''", "a\nb"},
           {"\"\"\"\na\\\n  b\"\"\"", "ab"}}) {
    const auto input = "b = " + literal;
    Document<cursor_test::Text> semantic;
    ASSERT_TRUE(
        hosq::detail::decode_into<toml::Reader<>>(semantic, input).is_ok());
    EXPECT_EQ(*semantic.b, expected);
    std::string output;
    const auto writer_error =
        hosq::dump<json::CompactWriter<>>(semantic, output);
    ASSERT_FALSE(writer_error) << writer_error.detail;
    Document<cursor_test::Text> decoded;
    ASSERT_TRUE(
        hosq::detail::decode_into<json::SimpleReader>(decoded, output).is_ok());
    EXPECT_EQ(*decoded.b, expected);
  }
}

TEST(TypeCodec, JsonTextDoesNotDoubleEscapeInBinaryFormats) {
  const std::string input = R"("a\n\u65e5\\b")";
  cursor_test::Text original;
  ASSERT_TRUE(
      hosq::detail::decode_into<json::SimpleReader>(original, input).is_ok());
  EXPECT_EQ(original.value(), "a\n日\\b");
  std::string output;
  const auto writer_error = hosq::dump<msgpack::Writer<>>(original, output);
  ASSERT_FALSE(writer_error) << writer_error.detail;
  cursor_test::Text text;
  ASSERT_TRUE(
      hosq::detail::decode_into<msgpack::Reader<>>(text, output).is_ok());
  EXPECT_EQ(text.value(), original.value());
}

TEST(TypeCodec, NativeScalarEncodingRespectsNumericAndRootLimits) {
  Document<types::Uint64> document;
  *document.b = std::numeric_limits<std::uint64_t>::max();
  auto oversized = [&]<class W>() -> auto {
    std::string output;
    const auto writer_error = hosq::dump<W>(document, output);
    EXPECT_TRUE(writer_error);
    EXPECT_EQ(writer_error.code, ErrorCode::out_of_range);
  };
  oversized.template operator()<bson::Writer<>>();
  oversized.template operator()<toml::Writer<>>();
  auto scalar_root = [&]<class W>() -> auto {
    types::Int64 integer;
    std::string output;
    const auto writer_error = hosq::dump<W>(integer, output);
    EXPECT_TRUE(writer_error);
    EXPECT_EQ(writer_error.code, ErrorCode::unsupported_type);
  };
  scalar_root.template operator()<bson::Writer<>>();
  scalar_root.template operator()<toml::Writer<>>();
  for (double value : {std::numeric_limits<double>::infinity(),
                       std::numeric_limits<double>::quiet_NaN()}) {
    types::Float64 number;
    number.value() = value;
    std::string output;
    const auto writer_error = hosq::dump<json::CompactWriter<>>(number, output);
    EXPECT_TRUE(writer_error);
  }
}

TEST(TypeCodec, JsonFloat32RoundTripPreservesBinaryValue) {
  for (float value : {0.1f, std::numeric_limits<float>::denorm_min(),
                      std::numeric_limits<float>::max(), -0.0f}) {
    types::Float32 original;
    original.value() = value;
    std::string output;
    ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(original, output));
    types::Float32 decoded;
    ASSERT_TRUE(
        hosq::detail::decode_into<json::SimpleReader>(decoded, output).is_ok())
        << output;
    EXPECT_EQ(decoded.value(), value);
    EXPECT_EQ(std::signbit(decoded.value()), std::signbit(value));
  }
}

TEST(TypeCodec, ExplicitLongDoublePipelineChecksBinary64Conversion) {
  using Value =
      Elem<scan::scalar | decode::floating<long double> | store::assign,
           encode::value>;
  Value exact;
  exact.value() = 1.25L;
  std::string output;
  const auto writer_error = hosq::dump<json::CompactWriter<>>(exact, output);
  ASSERT_FALSE(writer_error);
  Value decoded;
  ASSERT_TRUE(
      hosq::detail::decode_into<json::SimpleReader>(decoded, output).is_ok());
  EXPECT_EQ(decoded.value(), exact.value());
  if constexpr (std::numeric_limits<long double>::digits >
                std::numeric_limits<double>::digits) {
    Value wider;
    wider.value() = std::nextafter(1.0L, 2.0L);
    std::string rejected;
    EXPECT_TRUE(hosq::dump<json::CompactWriter<>>(wider, rejected));
  }
  if constexpr (std::numeric_limits<long double>::max_exponent >
                    std::numeric_limits<double>::max_exponent ||
                std::numeric_limits<long double>::digits >
                    std::numeric_limits<double>::digits) {
    for (long double value : {std::numeric_limits<long double>::max(),
                              -std::numeric_limits<long double>::max()}) {
      Value number;
      number.value() = value;
      std::string rejected;
      EXPECT_EQ(hosq::dump<json::CompactWriter<>>(number, rejected).code,
                ErrorCode::out_of_range);
      auto check_native = [&]<class W>() -> auto {
        std::string encoded;
        W native_writer(encoded);
        EXPECT_FALSE(native_writer.write_number(value));
        EXPECT_EQ(native_writer.error().code, ErrorCode::out_of_range);
      };
      check_native.template operator()<msgpack::Writer<>>();
      check_native.template operator()<bson::Writer<>>();
      check_native.template operator()<toml::Writer<>>();
    }
  }
}

TEST(TypeCodec, NativeDocumentKeysMustBeText) {
  struct InvalidKey {
    Entry<types::Int64, types::Int64> entry;
  };

  const InvalidKey value;
  auto check = [&]<class W>() -> auto {
    std::string output;
    const auto writer_error = hosq::dump<W>(value, output);
    EXPECT_TRUE(writer_error);
    EXPECT_EQ(writer_error.code, ErrorCode::type_mismatch);
  };
  check.template operator()<bson::Writer<>>();
  check.template operator()<toml::Writer<>>();
}

}  // namespace
