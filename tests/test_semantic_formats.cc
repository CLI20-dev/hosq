#include <gtest/gtest.h>

#include <tuple>
#include <type_traits>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;

template <class Field>
struct Document {
  Entry<Key<"v">, Field> v;
};

template <class Field, class W>
void unsupported_encoding() {
  Document<Field> value;
  std::string output;
  const auto writer_error = hosq::dump<W>(value, output);
  EXPECT_TRUE(writer_error);
}

template <class Field>
void json_rejects_semantic_type() {
  Field value;
  EXPECT_EQ(hosq::detail::parse_value<json::SimpleReader>(value, "null").code,
            ErrorCode::unsupported_type);
  EXPECT_EQ(
      hosq::detail::parse_value<json::SimpleReader>(value, "\"1970-01-01\"")
          .code,
      ErrorCode::unsupported_type);
  unsupported_encoding<Field, json::CompactWriter<>>();
}

TEST(SemanticFormats, JsonDoesNotInventStringsOrExtendedJson) {
  []<class... Field>(std::tuple<Field...>*)
      -> auto {
    (json_rejects_semantic_type<Field>(), ...);
  }(static_cast<
          std::tuple<types::Instant, types::OffsetDateTime, types::LocalDateTime,
                     types::LocalDate, types::LocalTime, types::Decimal128,
                     types::ObjectId, types::BsonTimestamp, types::Extension>*>(
          nullptr));
}

TEST(SemanticFormats, UnsupportedBinaryAndTomlTypesFailExplicitly) {
  []<class... Field>(
      std::tuple<Field...>*) -> auto {
    (unsupported_encoding<Field, bson::Writer<>>(), ...);
    (unsupported_encoding<Field, msgpack::Writer<>>(), ...);
  }(static_cast<std::tuple<types::OffsetDateTime, types::LocalDateTime,
                             types::LocalDate, types::LocalTime>*>(nullptr));
  []<class... Field>(std::tuple<Field...>*) -> auto {
    (unsupported_encoding<Field, msgpack::Writer<>>(), ...);
    (unsupported_encoding<Field, toml::Writer<>>(), ...);
  }(static_cast<std::tuple<types::Decimal128, types::ObjectId,
                                            types::BsonTimestamp>*>(nullptr));
  unsupported_encoding<types::Extension, bson::Writer<>>();
  unsupported_encoding<types::Extension, toml::Writer<>>();
  Document<types::Decimal128> decimal;
  EXPECT_EQ(hosq::detail::parse_value<toml::Reader<>>(decimal, "v = 1.0").code,
            ErrorCode::unsupported_type);
  types::ObjectId object_id;
  EXPECT_EQ(hosq::detail::parse_value<msgpack::Reader<>>(object_id,
                                                         std::string("\xc0", 1))
                .code,
            ErrorCode::unsupported_type);
}

template <class W, class R>
auto instant_roundtrip(const InstantValue& value) -> InstantValue {
  Document<types::Instant> source;
  *source.v = value;
  std::string output;
  const auto writer_error = hosq::dump<W>(source, output);
  EXPECT_FALSE(writer_error) << writer_error.detail;
  Document<types::Instant> decoded;
  EXPECT_TRUE(hosq::detail::parse_value<R>(decoded, output).is_ok());
  return *decoded.v;
}

TEST(SemanticFormats, InstantCrossesBsonMessagePackAndTomlWithoutLoss) {
  for (InstantValue value :
       {InstantValue{.seconds = -1, .nanoseconds = 999000000},
        InstantValue{.seconds = 0, .nanoseconds = 0},
        InstantValue{.seconds = 1700000000, .nanoseconds = 123000000}}) {
    const auto bson_value =
        instant_roundtrip<bson::Writer<>, bson::Reader<>>(value);
    const auto msgpack_value =
        instant_roundtrip<msgpack::Writer<>, msgpack::Reader<>>(bson_value);
    const auto toml_value =
        instant_roundtrip<toml::Writer<>, toml::Reader<>>(msgpack_value);
    EXPECT_EQ(toml_value, value);
  }
}

TEST(SemanticFormats, ExplicitOffsetTargetConversionNeverUsesLocalTimezone) {
  Document<types::Instant> instant;
  ASSERT_TRUE(hosq::detail::parse_value<toml::Reader<>>(
                  instant, "v=1970-01-01T01:00:00+01:00")
                  .is_ok());
  EXPECT_EQ(*instant.v, (InstantValue{0, 0}));
  EXPECT_FALSE(
      hosq::detail::parse_value<toml::Reader<>>(instant, "v=1970-01-01T01:00:00")
          .is_ok());
  Document<types::OffsetDateTime> offset;
  ASSERT_TRUE(hosq::detail::parse_value<toml::Reader<>>(
                  offset, "v=1970-01-01T01:00:00+01:00")
                  .is_ok());
  EXPECT_EQ(offset.v->offset_minutes, 60);
}

static_assert(std::same_as<types::Instant::storage_type, InstantValue>);
static_assert(std::same_as<types::Decimal128::storage_type, Decimal128Value>);
static_assert(!std::same_as<InstantValue, BsonTimestampValue>);

}  // namespace
