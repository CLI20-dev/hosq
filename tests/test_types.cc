#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/types.hh"

namespace {

using namespace hosq;
using EC = ErrorCode;

auto scalar_octets(std::initializer_list<unsigned> values) -> std::string {
  std::string result;
  for (auto value : values) result += static_cast<char>(value);
  return result;
}

template <class Scalar, class Reader>
auto scalar_error(std::string_view source) -> Error {
  if constexpr (std::same_as<Scalar, types::String>) {
    Document<Scalar> doc;
    doc.assign(source);
    return parse<Reader>(doc);
  }
  Scalar scalar;
  return hosq::detail::decode_into<Reader>(scalar, source);
}

template <class Scalar>
void check_json_category(std::string_view source, EC expected) {
  EXPECT_EQ((scalar_error<Scalar, json::SimpleReader>(source)).code, expected)
      << source;
  EXPECT_EQ((scalar_error<Scalar, json::FastReader<>>(source)).code, expected)
      << source;
}

template <class T>
concept FloatSchema = requires { typename types::Float<T>; };

static_assert(FloatSchema<float> && FloatSchema<double>);
static_assert(!FloatSchema<long double>);
static_assert(!FloatSchema<int>);
static_assert(std::same_as<types::Int<>::storage_type, std::int64_t>);
static_assert(std::same_as<types::Uint<>::storage_type, std::uint64_t>);
static_assert(std::same_as<types::Float<>::storage_type, double>);
static_assert(std::same_as<types::Bool::storage_type, bool>);
static_assert(std::same_as<types::String::storage_type, std::string_view>);
static_assert(std::same_as<types::Bytes::storage_type, BytesValue>);
static_assert(std::same_as<types::Int8::storage_type, std::int8_t>);
static_assert(std::same_as<types::Int16::storage_type, std::int16_t>);
static_assert(std::same_as<types::Int32::storage_type, std::int32_t>);
static_assert(std::same_as<types::Int64::storage_type, std::int64_t>);
static_assert(std::same_as<types::Uint8::storage_type, std::uint8_t>);
static_assert(std::same_as<types::Uint16::storage_type, std::uint16_t>);
static_assert(std::same_as<types::Uint32::storage_type, std::uint32_t>);
static_assert(std::same_as<types::Uint64::storage_type, std::uint64_t>);
static_assert(std::same_as<types::Float32::storage_type, float>);
static_assert(std::same_as<types::Float64::storage_type, double>);

TEST(ScalarTypes, JsonIntegerAndFloat64WireForms) {
  for (auto input : {"1", "-1", "0"}) {
    check_json_category<types::Int<>>(input, EC::ok);
    check_json_category<types::Float<>>(input, EC::ok);
    check_json_category<types::Float32>(input, EC::type_mismatch);
  }
  for (auto input : {"1.0", "1e0", "-0.0"}) {
    check_json_category<types::Int<>>(input, EC::type_mismatch);
    check_json_category<types::Uint<>>(input, EC::type_mismatch);
    check_json_category<types::Float<>>(input, EC::ok);
  }
  for (auto input : {R"("42")", R"("1.0")", "true", "null"}) {
    check_json_category<types::Int<>>(input, EC::type_mismatch);
    check_json_category<types::Uint<>>(input, EC::type_mismatch);
    check_json_category<types::Float<>>(input, EC::type_mismatch);
  }
}

TEST(ScalarTypes, LegacyNumberStillAcceptsIntegralNativeFloat) {
  using Legacy = Elem<scan::scalar | decode::detail::number<int> | store::assign,
                      encode::value>;
  auto integral_float = scalar_octets({0xcb, 0x40, 0x45, 0, 0, 0, 0, 0, 0});
  Legacy old_value;
  ASSERT_TRUE(
      hosq::detail::decode_into<msgpack::Reader<>>(old_value, integral_float)
          .is_ok());
  EXPECT_EQ(old_value.value(), 42);
  EXPECT_EQ((scalar_error<types::Int<>, msgpack::Reader<>>(integral_float)).code,
            EC::type_mismatch);
  EXPECT_EQ(
      (scalar_error<types::Float<>, msgpack::Reader<>>(scalar_octets({42})))
          .code,
      EC::type_mismatch);
}

TEST(ScalarTypes, StrictNumbersRejectMalformedJsonGrammar) {
  for (auto source : {"01", "-01", "+1", "00", "-"}) {
    EXPECT_FALSE(
        (scalar_error<types::Int<>, json::SimpleReader>(source)).is_ok());
    EXPECT_FALSE(
        (scalar_error<types::Int<>, json::FastReader<>>(source)).is_ok());
  }
  for (auto source : {"01.5", "1.e2", "-.5", "1.", ".5", "1e", "1e+"}) {
    EXPECT_FALSE(
        (scalar_error<types::Float<>, json::SimpleReader>(source)).is_ok());
    EXPECT_FALSE(
        (scalar_error<types::Float<>, json::FastReader<>>(source)).is_ok());
  }
}

TEST(ScalarTypes, JsonIntegerBoundsAndUnsignedSign) {
  for (auto [input, expected] : {std::pair{"-128", EC::ok},
                                 {"127", EC::ok},
                                 {"-129", EC::out_of_range},
                                 {"128", EC::out_of_range}})
    check_json_category<types::Int8>(input, expected);
  for (auto [input, expected] : {std::pair{"0", EC::ok},
                                 {"255", EC::ok},
                                 {"-1", EC::out_of_range},
                                 {"256", EC::out_of_range}})
    check_json_category<types::Uint8>(input, expected);
  check_json_category<types::Int<>>("-9223372036854775808", EC::ok);
  check_json_category<types::Int<>>("9223372036854775807", EC::ok);
  check_json_category<types::Int<>>("9223372036854775808", EC::out_of_range);
  check_json_category<types::Uint<>>("18446744073709551615", EC::ok);
  check_json_category<types::Uint<>>("18446744073709551616", EC::out_of_range);
}

TEST(ScalarTypes, NativeIntegerBoundsDoNotPassThroughDouble) {
  auto largest = scalar_octets({0xcf, 255, 255, 255, 255, 255, 255, 255, 255});
  types::Uint<> value;
  ASSERT_TRUE(
      hosq::detail::decode_into<msgpack::Reader<>>(value, largest).is_ok());
  EXPECT_EQ(value.value(), std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ((scalar_error<types::Int<>, msgpack::Reader<>>(largest)).code,
            EC::out_of_range);
  EXPECT_EQ(
      (scalar_error<types::Uint<>, msgpack::Reader<>>(scalar_octets({255})))
          .code,
      EC::out_of_range);
  types::Int<> smallest;
  ASSERT_TRUE(hosq::detail::decode_into<msgpack::Reader<>>(
                  smallest, scalar_octets({0xd3, 128, 0, 0, 0, 0, 0, 0, 0}))
                  .is_ok());
  EXPECT_EQ(smallest.value(), std::numeric_limits<std::int64_t>::min());
}

TEST(ScalarTypes, FloatNarrowingRequiresExactRepresentation) {
  check_json_category<types::Float<float>>("1.5", EC::ok);
  check_json_category<types::Float<float>>("0.1", EC::out_of_range);
  check_json_category<types::Float<float>>("1e100", EC::out_of_range);
  check_json_category<types::Float<float>>("1e-100", EC::out_of_range);
  types::Float<float> negative_zero;
  ASSERT_TRUE(
      hosq::detail::decode_into<json::SimpleReader>(negative_zero, "-0.0")
          .is_ok());
  EXPECT_TRUE(std::signbit(negative_zero.value()));
  auto double_point_one =
      scalar_octets({0xcb, 0x3f, 0xb9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x9a});
  EXPECT_EQ(
      (scalar_error<types::Float<float>, msgpack::Reader<>>(double_point_one))
          .code,
      EC::out_of_range);
  types::Float<> promoted;
  ASSERT_TRUE(hosq::detail::decode_into<msgpack::Reader<>>(
                  promoted, scalar_octets({0xca, 0x3f, 0xc0, 0, 0}))
                  .is_ok());
  EXPECT_EQ(promoted.value(), 1.5);
}

TEST(ScalarTypes, BoolNullAndTextDoNotCoerceQuotedLiterals) {
  check_json_category<types::Bool>("true", EC::ok);
  check_json_category<types::Bool>("false", EC::ok);
  check_json_category<types::Null>("null", EC::ok);
  for (auto input : {R"("true")", R"("false")", "1", "null"})
    check_json_category<types::Bool>(input, EC::type_mismatch);
  for (auto input : {R"("null")", "false", "0"})
    check_json_category<types::Null>(input, EC::type_mismatch);
  for (auto input : {"true", "null", "42", "1.5"})
    check_json_category<types::String>(input, EC::type_mismatch);
}

TEST(ScalarTypes, NativeNonFiniteFloatsAndSignedZeroKeepMeaning) {
  for (double expected : {0.0, -0.0, std::numeric_limits<double>::infinity(),
                          -std::numeric_limits<double>::infinity(),
                          std::numeric_limits<double>::quiet_NaN()}) {
    types::Float<> source;
    source.value() = expected;
    std::string encoded;
    msgpack::Writer writer(encoded);
    ASSERT_FALSE(dump(source, writer));
    types::Float<float> result;
    ASSERT_TRUE(
        hosq::detail::decode_into<msgpack::Reader<>>(result, encoded).is_ok());
    if (std::isnan(expected)) {
      EXPECT_TRUE(std::isnan(result.value()));
    } else {
      EXPECT_EQ(result.value(), expected);
      EXPECT_EQ(std::signbit(result.value()), std::signbit(expected));
    }
  }
}

TEST(ScalarTypes, Float32JsonRoundTripRetainsItsExactValue) {
  for (float expected : {0.1f, -0.1f, std::numeric_limits<float>::max(),
                         std::numeric_limits<float>::denorm_min(), -0.0f}) {
    types::Float32 source;
    source.value() = expected;
    std::string encoded;
    json::CompactWriter writer(encoded);
    ASSERT_FALSE(dump(source, writer));
    auto check = [&]<class Reader>() -> auto {
      types::Float32 result;
      ASSERT_TRUE(hosq::detail::decode_into<Reader>(result, encoded).is_ok())
          << encoded;
      EXPECT_EQ(result.value(), expected);
      EXPECT_EQ(std::signbit(result.value()), std::signbit(expected));
    };
    check.template operator()<json::SimpleReader>();
    check.template operator()<json::FastReader<>>();
  }
}

TEST(ScalarTypes, TomlNumericalCategoriesStayStrict) {
  struct SignedDocument {
    Entry<Key<"v">, types::Int<>> v;
  };

  struct UnsignedDocument {
    Entry<Key<"v">, types::Uint<>> v;
  };

  struct FloatDocument {
    Entry<Key<"v">, types::Float<>> v;
  };

  for (auto input : {"v = 1.0", "v = 1e0", "v = inf", "v = nan"}) {
    SignedDocument integer;
    UnsignedDocument unsigned_integer;
    FloatDocument floating;
    EXPECT_EQ(hosq::detail::decode_into<toml::Reader<>>(integer, input).code,
              EC::type_mismatch);
    EXPECT_EQ(
        hosq::detail::decode_into<toml::Reader<>>(unsigned_integer, input).code,
        EC::type_mismatch);
    EXPECT_TRUE(
        hosq::detail::decode_into<toml::Reader<>>(floating, input).is_ok());
  }
  FloatDocument floating;
  EXPECT_EQ(hosq::detail::decode_into<toml::Reader<>>(floating, "v = 1").code,
            EC::type_mismatch);
  UnsignedDocument unsigned_integer;
  EXPECT_EQ(
      hosq::detail::decode_into<toml::Reader<>>(unsigned_integer, "v = -1").code,
      EC::out_of_range);
}

TEST(ScalarTypes, TextUnescapesUnicodeSurrogatesAndEmbeddedNul) {
  const std::string source = R"("A\n\t\"\\\u0000\u65e5\uD83D\uDE00")";
  const std::string expected = std::string("A\n\t\"\\\0", 6) + "日😀";
  auto check = [&]<class Reader>() -> auto {
    Document<types::String> value;
    value.assign(source);
    ASSERT_FALSE(parse<Reader>(value));
    EXPECT_EQ(value->value(), expected);
    std::string output;
    json::CompactWriter writer(output);
    ASSERT_FALSE(dump(*value, writer));
    Document<types::String> again;
    again.assign(output);
    ASSERT_FALSE(parse<Reader>(again));
    EXPECT_EQ(again->value(), expected);
  };
  check.template operator()<json::SimpleReader>();
  check.template operator()<json::FastReader<>>();
}

TEST(ScalarTypes, TextDoesNotUnescapeTwice) {
  for (auto source : {R"("\\n")", R"("\\u0061")", R"("\\\"")"}) {
    Document<types::String> value;
    value.assign(source);
    ASSERT_FALSE(parse<json::SimpleReader>(value));
    std::string output;
    json::CompactWriter writer(output);
    ASSERT_FALSE(dump(*value, writer));
    EXPECT_EQ(output, source);
  }
}

TEST(ScalarTypes, TextRejectsBrokenSurrogatesAndInvalidUtf8) {
  for (auto source : {R"("\uD800")", R"("\uDC00")", R"("\uD800\u0041")",
                      R"("\uD800\uD800")"}) {
    EXPECT_FALSE(
        (scalar_error<types::String, json::SimpleReader>(source)).is_ok());
    EXPECT_FALSE(
        (scalar_error<types::String, json::FastReader<>>(source)).is_ok());
  }
  auto invalid = std::string("\"") + scalar_octets({0xc0, 0xaf}) + '"';
  EXPECT_FALSE(
      (scalar_error<types::String, json::SimpleReader>(invalid)).is_ok());
  EXPECT_FALSE(
      (scalar_error<types::String, json::FastReader<>>(invalid)).is_ok());
}

TEST(ScalarTypes, DocumentKeepsTextAfterInputHasGoneAway) {
  Document<types::String> value;
  {
    std::string source = R"("owned\ntext")";
    value.assign(source);
    ASSERT_FALSE(parse<json::SimpleReader>(value));
    source.assign(source.size(), 'x');
  }
  EXPECT_EQ(value->value(), "owned\ntext");
}

TEST(ScalarTypes, TextRejectsBinaryAndNativeExtensions) {
  auto binary = scalar_octets({0xc4, 2, 0, 255});
  auto extension = scalar_octets({0xd4, 255, 42});
  EXPECT_EQ((scalar_error<types::String, msgpack::Reader<>>(binary)).code,
            EC::type_mismatch);
  EXPECT_FALSE(
      (scalar_error<types::String, msgpack::Reader<>>(extension)).is_ok());
  EXPECT_FALSE(
      (scalar_error<types::Bytes, msgpack::Reader<>>(extension)).is_ok());
  EXPECT_EQ((scalar_error<types::Bytes, msgpack::Reader<>>(
                 scalar_octets({0xa1}) + "a"))
                .code,
            EC::type_mismatch);
}

TEST(ScalarTypes, BytesOwnPayloadAfterInputIsDestroyed) {
  types::Bytes value;
  {
    std::string source = scalar_octets({0xc4, 3, 0, 255, 42});
    ASSERT_TRUE(
        hosq::detail::decode_into<msgpack::Reader<>>(value, source).is_ok());
    source.assign(source.size(), 'x');
  }
  EXPECT_EQ(
      value.value().value,
      (std::vector<std::byte>{std::byte{0}, std::byte{255}, std::byte{42}}));
  EXPECT_EQ(value.value().subtype, 0);
}

struct TypedScalarRecord {
  Entry<Key<"integer">, types::Int<>> integer;
  Entry<Key<"real">, types::Float<>> real;
  Entry<Key<"text">, types::String> text;
  Entry<Key<"flag">, types::Bool> flag;
};

template <class Writer, class Reader>
void typed_scalar_roundtrip(const TypedScalarRecord& source) {
  std::string output;
  Writer writer(output);
  ASSERT_FALSE(dump(source, writer)) << writer.error().detail;
  Document<TypedScalarRecord> doc;
  doc.assign(output);
  const auto status = parse<Reader>(doc);
  ASSERT_TRUE(status.is_ok()) << to_string(status.code) << ": " << status.detail;
  const auto& result = *doc;
  EXPECT_EQ(*result.integer, *source.integer);
  EXPECT_EQ(*result.real, *source.real);
  EXPECT_EQ(*result.text, *source.text);
  EXPECT_EQ(*result.flag, *source.flag);
}

TEST(ScalarTypes, SameSchemaRoundTripsAllFourFormats) {
  TypedScalarRecord value;
  *value.integer = -9007199254740993LL;
  *value.real = 1.5;
  *value.text = std::string_view("日本語\n\\\"\0z", 14);
  *value.flag = true;
  typed_scalar_roundtrip<json::CompactWriter<>, json::SimpleReader>(value);
  typed_scalar_roundtrip<msgpack::Writer<>, msgpack::Reader<>>(value);
  typed_scalar_roundtrip<bson::Writer<>, bson::Reader<>>(value);
  typed_scalar_roundtrip<toml::Writer<>, toml::Reader<>>(value);
}

TEST(ScalarTypes, JsonTextCanTravelThroughEveryOtherFormat) {
  const std::string json_input =
      R"({"integer":42,"real":2.5,"text":"a\n\uD83D\uDE00\\u0061","flag":false})";
  Document<TypedScalarRecord> doc;
  doc.assign(json_input);
  ASSERT_FALSE(parse<json::SimpleReader>(doc));
  const auto& value = *doc;
  EXPECT_EQ(*value.text, "a\n😀\\u0061");
  typed_scalar_roundtrip<msgpack::Writer<>, msgpack::Reader<>>(value);
  typed_scalar_roundtrip<bson::Writer<>, bson::Reader<>>(value);
  typed_scalar_roundtrip<toml::Writer<>, toml::Reader<>>(value);
}

}  // namespace
