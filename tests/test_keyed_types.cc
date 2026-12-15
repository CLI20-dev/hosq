#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {
namespace t = hosq::types;

using Values =
    std::tuple<t::Int8, t::Int16, t::Int32, t::Int64, t::Uint8, t::Uint16,
               t::Uint32, t::Uint64, t::Float32, t::Float64, t::Bool, t::Null,
               cursor_test::Text, t::Bytes, t::Instant, t::OffsetDateTime,
               t::LocalDateTime, t::LocalDate, t::LocalTime, t::Decimal128,
               t::ObjectId, t::BsonTimestamp, t::Extension>;
static_assert([]<class... E>(std::type_identity<std::tuple<E...>>) -> auto {
  return ((std::same_as<typename hosq::Field<"k", E>::value_type::storage_type,
                        typename E::storage_type> &&
           !hosq::detail::IsOmitAbsentField<hosq::Field<"k", E>>::value) &&
          ...);
}(std::type_identity<Values>{}));
static_assert(std::same_as<t::Int<>, t::Int64>);
static_assert(std::same_as<t::Uint<>, t::Uint64>);
static_assert(std::same_as<t::Float<>, t::Float64>);
static_assert(std::same_as<t::Int<std::int16_t>, t::Int16>);
static_assert(std::same_as<t::Uint<std::uint16_t>, t::Uint16>);
static_assert(std::same_as<t::Float<float>, t::Float32>);
// Keep built-in decoder steps visible to backend specializations.
static_assert(
    std::same_as<hosq::Field<"k", t::Uint64>::value_type::decoder_type,
                 std::remove_cvref_t<
                     decltype(hosq::scan::scalar |
                              hosq::decode::unsigned_integer<std::uint64_t> |
                              hosq::store::once)>>);
static_assert(
    std::same_as<hosq::Field<"k", t::Array<t::String>>::value_type::decoder_type,
                 std::remove_cvref_t<decltype(hosq::decode::array<t::String> |
                                              hosq::store::once)>>);

template <class S>
using ObjectValue =
    hosq::Elem<hosq::scan::object | hosq::decode::to<S> | hosq::store::assign,
               hosq::encode::value>;

struct Address {
  hosq::Field<"city", cursor_test::Text> city;
};

struct User {
  hosq::Field<"id", hosq::types::Uint64> id;
  hosq::Field<"ids", cursor_test::List<t::Uint64>> ids;
  hosq::Entry<hosq::Key<"address">, ObjectValue<Address>> address;
  hosq::Field<"scores", t::Mapping<cursor_test::Text, t::Int64>> scores;
};

using Nickname = hosq::Optional<"nickname", cursor_test::Text>;
static_assert(std::same_as<Nickname::value_type::storage_type,
                           std::optional<std::string>>);
using RequiredName = hosq::Field<"name", cursor_test::Text>;
using DefaultName = hosq::Default<"name", cursor_test::Text>;
static_assert(std::is_default_constructible_v<RequiredName>);
static_assert(!std::is_default_constructible_v<DefaultName>);
static_assert(!std::is_constructible_v<RequiredName, const char*>);
static_assert(requires { hosq::Default<"count", t::Int64>{0}; });
static_assert(std::is_constructible_v<DefaultName, const char*>);
static_assert(std::is_default_constructible_v<Nickname>);
static_assert(sizeof(RequiredName) == sizeof(std::string));
static_assert(sizeof(DefaultName) == sizeof(std::string));
static_assert(std::same_as<DefaultName::value_type::storage_type, std::string>);
using OmittedName = hosq::Optional<"nickname", cursor_test::Text>;
static_assert(std::same_as<OmittedName::value_type::storage_type,
                           std::optional<std::string>>);

static_assert(hosq::detail::EntryT<Nickname>);
static_assert(hosq::detail::IsOptionalField<Nickname>::value);
static_assert(!hosq::detail::IsOptionalField<
              hosq::Field<"nickname", cursor_test::Text>>::value);

template <class Writer, class E>
auto encode(const E& value) -> std::string {
  std::string out;
  const auto writer_error = hosq::dump<Writer>(value, out);
  EXPECT_FALSE(writer_error) << writer_error.detail;
  return out;
}

TEST(FieldPresence, RequiredDefaultedAndOptionalFields) {
  using Writer = hosq::json::CompactWriter<>;
  auto check = []<class Reader>() -> auto {
    struct Defaults {
      DefaultName name{"guest"};
      hosq::Default<"empty", cursor_test::Text> empty{""};
      hosq::Default<"n", t::Int64, t::alias<"number">> n{7};
      OmittedName nickname;
    };
    struct Required {
      RequiredName name;
    };
    Required required;
    EXPECT_EQ(hosq::detail::parse_value<Reader>(required, "{}").code,
              hosq::ErrorCode::missing_required);
    Defaults defaults;
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(defaults, "{}"));
    EXPECT_EQ(encode<Writer>(defaults), R"({"name":"guest","empty":"","n":7})");
    Defaults present;
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(
        present, R"({"name":"","number":0,"nickname":""})"));
    EXPECT_EQ(*present.name, "");
    EXPECT_EQ(*present.n, 0);
    EXPECT_EQ(*present.nickname, "");
    Defaults duplicate;
    EXPECT_EQ(
        hosq::detail::parse_value<Reader>(duplicate, R"({"number":1,"n":2})")
            .code,
        hosq::ErrorCode::duplicate_member);
  };
  check.template operator()<hosq::json::SimpleReader>();
  check.template operator()<hosq::json::Reader<>>();
}

TEST(KeyedTypes, NestedSchemaCrossesJsonMessagePackAndBson) {
  ObjectValue<User> user;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(
          user,
          R"({"id":42,"ids":[1,2],"address":{"city":"a\nb"},"scores":{"n":-7}})")
          .is_ok());
  EXPECT_EQ(*user.value().address->city, "a\nb");
  const auto msgpack = encode<hosq::msgpack::Writer<>>(user);
  ObjectValue<User> from_msgpack;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::msgpack::Reader<>>(from_msgpack, msgpack)
          .is_ok());
  const auto bson = encode<hosq::bson::Writer<>>(from_msgpack);
  ObjectValue<User> from_bson;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::bson::Reader<>>(from_bson, bson).is_ok());
  EXPECT_EQ(
      encode<hosq::json::CompactWriter<>>(from_bson),
      R"({"id":42,"ids":[1,2],"address":{"city":"a\nb"},"scores":{"n":-7}})");
}

TEST(KeyedTypes, EmptyKeyIsNamedAndRootArrayUsesValueTypes) {
  struct Schema {
    hosq::Field<"", t::Uint64> empty;
  };

  cursor_test::List<ObjectValue<Schema>> root;
  ASSERT_TRUE(hosq::detail::parse_value<hosq::json::FastReader<>>(
                  root, R"([{"":7},{"":9}])")
                  .is_ok());
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(root), R"([{"":7},{"":9}])");
  t::Uint64 scalar;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(scalar, "42").is_ok());
  EXPECT_EQ(scalar.value(), 42U);
}

TEST(KeyedTypes, ArrayRowsTrackCanonicalAndAliasWritesIndependently) {
  struct Row {
    hosq::Field<"name", cursor_test::Text, t::alias<"label">> name;
  };
  auto check = []<class Reader>() -> auto {
    cursor_test::List<ObjectValue<Row>> rows;
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(
        rows, R"([{"name":""},{"label":"second"}])"));
    ASSERT_EQ(rows->size(), 2U);
    EXPECT_EQ(*rows->back().name, "second");
    cursor_test::List<ObjectValue<Row>> duplicate;
    EXPECT_EQ(hosq::detail::parse_value<Reader>(
                  duplicate, R"([{"name":""},{"label":"","name":"again"}])")
                  .code,
              hosq::ErrorCode::duplicate_member);
  };
  check.template operator()<hosq::json::SimpleReader>();
  check.template operator()<hosq::json::Reader<>>();
}

TEST(KeyedTypes, StringSchemaAtRootAndInArray) {
  using R = hosq::json::Reader<>;
  using W = hosq::json::CompactWriter<>;
  cursor_test::Text root;
  ASSERT_FALSE(hosq::detail::parse_value<R>(root, R"("a\nb")"));
  EXPECT_EQ(*root, "a\nb");
  EXPECT_EQ(encode<W>(root), R"("a\nb")");
  cursor_test::List<cursor_test::Text> array;
  ASSERT_FALSE(hosq::detail::parse_value<R>(array, R"(["","text"])"));
  EXPECT_EQ(encode<W>(array), R"(["","text"])");
}

TEST(KeyedTypes, FieldPreservesTheArrayValueCodec) {
  using R = hosq::json::Reader<>;
  using W = hosq::json::CompactWriter<>;

  struct Row {
    hosq::Field<"items", cursor_test::List<cursor_test::Text>> items;
  } row;

  EXPECT_EQ(encode<W>(row), R"({"items":[]})");
  EXPECT_EQ(hosq::detail::parse_value<R>(row, "{}").code,
            hosq::ErrorCode::missing_required);
  ASSERT_FALSE(hosq::detail::parse_value<R>(row, R"({"items":["x"]})"));
  EXPECT_EQ(encode<W>(row), R"({"items":["x"]})");
  EXPECT_EQ(hosq::detail::parse_value<R>(row, R"({"items":[],"items":[]})").code,
            hosq::ErrorCode::duplicate_member);
}

template <class Reader>
auto check_named_field_defaults() -> void {
  struct Patch {
    hosq::Field<"id", t::Uint64> id;
    hosq::Field<"ok", t::Bool> ok;
    hosq::Field<"clear", t::Null> clear;
    Nickname nickname;
  } patch;

  using W = hosq::json::CompactWriter<>;
  hosq::detail::Decoder<Reader> decoder;
  EXPECT_EQ(encode<W>(patch), R"({"id":0,"ok":false,"clear":null})");
  ASSERT_TRUE(decoder
                  .decode_document(
                      patch, R"({"ok":false,"clear":null,"id":0,"nickname":""})")
                  .is_ok());
  EXPECT_EQ(*patch.id, 0U);
  EXPECT_EQ(encode<W>(patch),
            R"({"id":0,"ok":false,"clear":null,"nickname":""})");

  patch = {};
  EXPECT_EQ(decoder.decode_document(patch, R"({"id":1,"id":2})").code,
            hosq::ErrorCode::duplicate_member);
  EXPECT_EQ(*patch.id, 1U);

  (*patch.nickname).reset();
  EXPECT_EQ(
      decoder.decode_document(patch, R"({"nickname":"a","nickname":"b"})").code,
      hosq::ErrorCode::duplicate_member);
  EXPECT_EQ(*patch.nickname, "a");
}

TEST(KeyedTypes, NamedDefaultsStoreOnceAndOmitAbsent) {
  check_named_field_defaults<hosq::json::SimpleReader>();
  check_named_field_defaults<hosq::json::FastReader<>>();
}

TEST(KeyedTypes, OptionalRunsCustomStepsWithTheirOriginalStorage) {
  constexpr auto read =
      hosq::scan::scalar | hosq::decode::integer<int> |
      hosq::action<int, int, [](int input, const auto& ctx) -> int {
        return 2 * input + ctx.value();
      }>;
  using Number = hosq::Elem<read | hosq::store::assign, hosq::encode::value>;

  struct Schema {
    hosq::Optional<"n", Number> number;
  } value;

  *value.number = 17;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(value, R"({"n":3})")
          .is_ok());
  EXPECT_EQ(*value.number, 6);
}

TEST(KeyedTypes, NamedContainersAndOptionalKeepValueEncoders) {
  using NumberText = hosq::Elem<hosq::scan::scalar | hosq::decode::integer<int> |
                                    hosq::store::assign,
                                hosq::encode::number<int> | hosq::encode::value>;

  struct Patch {
    hosq::Field<"ids", cursor_test::List<NumberText>> ids;
    hosq::Field<"scores", t::Mapping<cursor_test::Text, NumberText>> scores;
    hosq::Optional<"n", NumberText> number;
  } patch;

  using W = hosq::json::CompactWriter<>;
  EXPECT_EQ(encode<W>(patch), R"({"ids":[],"scores":{}})");
  ASSERT_TRUE(hosq::detail::parse_value<hosq::json::FastReader<>>(
                  patch, R"({"ids":[1],"scores":{"a":2},"n":3})")
                  .is_ok());
  EXPECT_EQ(encode<W>(patch), R"({"ids":["1"],"scores":{"a":"2"},"n":"3"})");
}

TEST(KeyedTypes, ExplicitEntryKeepsAssignmentPipeline) {
  struct Schema {
    hosq::Entry<hosq::Key<"id">, t::Uint64> id;
  } value;

  ASSERT_TRUE(hosq::detail::parse_value<hosq::json::FastReader<>>(
                  value, R"({"id":1,"id":2})")
                  .is_ok());
  EXPECT_EQ(*value.id, 2U);
}

TEST(KeyedTypes, EntryKeepsCustomPipeline) {
  using Legacy =
      hosq::Elem<hosq::scan::scalar | hosq::decode::detail::number<int> |
                     hosq::store::once,
                 hosq::encode::value>;

  struct Schema {
    hosq::Entry<hosq::Key<"n">, Legacy> n;
  } schema;

  ASSERT_TRUE(hosq::detail::parse_value<hosq::msgpack::Reader<>>(
                  schema, std::string("\x81\xa1n\xcb\x40\x45\0\0\0\0\0\0", 12))
                  .is_ok());
  EXPECT_EQ(*schema.n, 42);
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(schema), R"({"n":42})");
  EXPECT_EQ(hosq::detail::parse_value<hosq::json::FastReader<>>(
                schema, R"({"n":1,"n":2})")
                .code,
            hosq::ErrorCode::duplicate_member);
}

}  // namespace

TEST(FieldPresence, OptionalPolicyLeavesNullAcceptanceToValueCodec) {
  struct Schema {
    hosq::Optional<"nil", t::Null> nil;
  };

  Schema value;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(value, "{}").is_ok());
  EXPECT_FALSE(value.nil.has_value());
  ASSERT_TRUE(hosq::detail::parse_value<hosq::json::FastReader<>>(
                  value, R"({"nil":null})")
                  .is_ok());
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(value), R"({"nil":null})");
}

TEST(FieldPresence, OmissionComposesWithCustomValueEncoder) {
  using NumberText = hosq::Elem<hosq::scan::scalar | hosq::decode::integer<int> |
                                    hosq::store::once,
                                hosq::encode::number<int> | hosq::encode::value>;

  struct Patch {
    hosq::Default<"id", t::Uint64> id{0};
    hosq::Optional<"n", NumberText> n;
    hosq::Optional<"note", cursor_test::Text> note;
  } patch;

  using W = hosq::json::CompactWriter<>;
  ASSERT_TRUE(hosq::detail::parse_value<hosq::json::FastReader<>>(
                  patch, R"({"note":"","id":7})")
                  .is_ok());
  EXPECT_EQ(encode<W>(patch), R"({"id":7,"note":""})");
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(patch, R"({"n":0})")
          .is_ok());
  EXPECT_EQ(encode<W>(patch), R"({"id":7,"n":"0","note":""})");
}

namespace {

struct NonOptionalStorage {
  [[nodiscard]] auto has_value() const -> bool { return false; }
};

struct ProduceNonOptional {
  template <class Context>
  auto operator()(const Context&) const -> NonOptionalStorage {
    return {};
  }
};

struct EncodeNonOptional {
  auto operator()(const NonOptionalStorage&) const -> int { return 42; }
};

TEST(FieldPresence, EntryDoesNotOmitNonOptionalCustomStorage) {
  using Custom = hosq::Elem<hosq::step<ProduceNonOptional> | hosq::store::assign,
                            hosq::step<EncodeNonOptional> | hosq::encode::value>;

  struct Schema {
    hosq::Entry<hosq::Key<"custom">, Custom> custom;
  };

  Schema value;
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(value), R"({"custom":42})");
}

}  // namespace
