#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/fast_reader.hh"
#include "hosq/json/simple_reader.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"

namespace {
namespace t = hosq::types;
namespace v = hosq::types::value;

using Named =
    std::tuple<t::Int8<"k">, t::Int16<"k">, t::Int32<"k">, t::Int64<"k">,
               t::Uint8<"k">, t::Uint16<"k">, t::Uint32<"k">, t::Uint64<"k">,
               t::Float32<"k">, t::Float64<"k">, t::Bool<"k">, t::Null<"k">,
               t::String<"k">, t::Bytes<"k">, t::Instant<"k">,
               t::OffsetDateTime<"k">, t::LocalDateTime<"k">, t::LocalDate<"k">,
               t::LocalTime<"k">, t::Decimal128<"k">, t::ObjectId<"k">,
               t::BsonTimestamp<"k">, t::Extension<"k">>;
using Values =
    std::tuple<v::Int8, v::Int16, v::Int32, v::Int64, v::Uint8, v::Uint16,
               v::Uint32, v::Uint64, v::Float32, v::Float64, v::Bool, v::Null,
               v::String, v::Bytes, v::Instant, v::OffsetDateTime,
               v::LocalDateTime, v::LocalDate, v::LocalTime, v::Decimal128,
               v::ObjectId, v::BsonTimestamp, v::Extension>;
static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
  return (
      (std::same_as<
           typename std::tuple_element_t<I, Named>::value_type::storage_type,
           std::optional<
               typename std::tuple_element_t<I, Values>::storage_type>> &&
       hosq::detail::IsOmitAbsentField<std::tuple_element_t<I, Named>>::value) &&
      ...);
}(std::make_index_sequence<std::tuple_size_v<Named>>{}));
static_assert(std::same_as<t::Int<"k">, t::Int64<"k">>);
static_assert(std::same_as<t::Uint<"k">, t::Uint64<"k">>);
static_assert(std::same_as<t::Float<"k">, t::Float64<"k">>);
static_assert(std::same_as<t::Int<"k", std::int16_t>, t::Int16<"k">>);
static_assert(std::same_as<t::Uint<"k", std::uint16_t>, t::Uint16<"k">>);
static_assert(std::same_as<t::Float<"k", float>, t::Float32<"k">>);
static_assert(std::same_as<t::Try<t::Uint64<"id">>, hosq::Try<t::Uint64<"id">>>);
static_assert(!hosq::detail::ElemT<t::Try<v::Uint64>>);

template <class S>
using ObjectValue =
    hosq::Elem<hosq::scan::object | hosq::decode::to<S> | hosq::store::assign,
               hosq::encode::value>;

struct Address {
  t::String<"city"> city;
};
struct User {
  hosq::types::Uint64<"id"> id;
  t::Array<"ids", v::Uint64> ids;
  t::Field<"address", ObjectValue<Address>> address;
  t::Mapping<"scores", v::String, v::Int64> scores;
};
using Nickname = t::Optional<"nickname", v::String>;
static_assert(std::same_as<Nickname::value_type::storage_type,
                           std::optional<std::string>>);
static_assert(
    std::same_as<Nickname, t::Optional<"nickname", v::String, t::omit_absent>>);

static_assert(!hosq::detail::TryT<Nickname>);
static_assert(hosq::detail::EntryT<Nickname>);
static_assert(hosq::detail::IsOptionalField<Nickname>::value);
static_assert(!hosq::detail::IsOptionalField<
              t::Field<"nickname", v::Optional<v::String>>>::value);

template <class Writer, class E>
std::string encode(const E& value) {
  std::string out;
  Writer writer(out);
  EXPECT_TRUE(hosq::encode_into(value, writer)) << writer.error().detail;
  return out;
}

TEST(KeyedTypes, NestedSchemaCrossesJsonMessagePackAndBson) {
  ObjectValue<User> user;
  ASSERT_TRUE(
      hosq::decode_document_into<hosq::json::FastReader<>>(
          user,
          R"({"id":42,"ids":[1,2],"address":{"city":"a\nb"},"scores":{"n":-7}})")
          .is_ok());
  EXPECT_EQ(*user.value().address->city, "a\nb");
  const auto msgpack = encode<hosq::msgpack::Writer<>>(user);
  ObjectValue<User> from_msgpack;
  ASSERT_TRUE(
      hosq::decode_document_into<hosq::msgpack::Reader<>>(from_msgpack, msgpack)
          .is_ok());
  const auto bson = encode<hosq::bson::Writer<>>(from_msgpack);
  ObjectValue<User> from_bson;
  ASSERT_TRUE(
      hosq::decode_document_into<hosq::bson::Reader<>>(from_bson, bson).is_ok());
  EXPECT_EQ(
      encode<hosq::json::CompactWriter<>>(from_bson),
      R"({"id":42,"ids":[1,2],"address":{"city":"a\nb"},"scores":{"n":-7}})");
}

TEST(KeyedTypes, EmptyKeyIsNamedAndRootArrayUsesValueTypes) {
  struct Schema {
    t::Uint64<""> empty;
  };
  v::Array<ObjectValue<Schema>> root;
  ASSERT_TRUE(hosq::decode_document_into<hosq::json::FastReader<>>(
                  root, R"([{"":7},{"":9}])")
                  .is_ok());
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(root), R"([{"":7},{"":9}])");
  v::Uint64 scalar;
  ASSERT_TRUE(hosq::decode_document_into<hosq::json::FastReader<>>(scalar, "42")
                  .is_ok());
  EXPECT_EQ(scalar.value(), 42U);
}

template <class Reader>
auto check_named_field_defaults() -> void {
  struct Patch {
    t::Try<t::Uint64<"id">> id;
    t::Try<t::Bool<"ok">> ok;
    t::Try<t::Null<"clear">> clear;
    Nickname nickname;
  } patch;
  using W = hosq::json::CompactWriter<>;
  hosq::Decoder<Reader> decoder;
  EXPECT_EQ(encode<W>(patch), "{}");
  ASSERT_TRUE(decoder
                  .decode_document(
                      patch, R"({"ok":false,"clear":null,"id":0,"nickname":""})")
                  .is_ok());
  ASSERT_TRUE(patch.id->has_value());
  EXPECT_EQ(**patch.id, 0U);
  EXPECT_EQ(encode<W>(patch),
            R"({"id":0,"ok":false,"clear":null,"nickname":""})");

  ASSERT_TRUE(decoder.decode_document(patch, "{}").is_ok());
  EXPECT_EQ(decoder.decode_document(patch, R"({"id":7})").code,
            hosq::ErrorCode::duplicate_member);
  patch.id->reset();
  EXPECT_EQ(decoder.decode_document(patch, R"({"id":1,"id":2})").code,
            hosq::ErrorCode::duplicate_member);
  EXPECT_EQ(*patch.id, 1U);

  patch.nickname->reset();
  EXPECT_EQ(
      decoder.decode_document(patch, R"({"nickname":"a","nickname":"b"})").code,
      hosq::ErrorCode::duplicate_member);
  EXPECT_EQ(*patch.nickname, "a");
}

TEST(KeyedTypes, NamedDefaultsStoreOnceAndOmitAbsent) {
  check_named_field_defaults<hosq::json::SimpleReader>();
  check_named_field_defaults<hosq::json::FastReader<>>();
}

TEST(KeyedTypes, NamedContainersAndOptionalKeepValueEncoders) {
  using NumberText = hosq::Elem<hosq::scan::scalar | hosq::decode::integer<int> |
                                    hosq::store::assign,
                                hosq::encode::number<int> | hosq::encode::value>;
  struct Patch {
    t::Try<t::Array<"ids", NumberText>> ids;
    t::Try<t::Mapping<"scores", v::String, NumberText>> scores;
    t::Optional<"n", NumberText> number;
  } patch;
  using W = hosq::json::CompactWriter<>;
  EXPECT_EQ(encode<W>(patch), "{}");
  ASSERT_TRUE(hosq::decode_document_into<hosq::json::FastReader<>>(
                  patch, R"({"ids":[1],"scores":{"a":2},"n":3})")
                  .is_ok());
  EXPECT_EQ(encode<W>(patch), R"({"ids":["1"],"scores":{"a":"2"},"n":"3"})");
}

TEST(KeyedTypes, ExplicitFieldKeepsAssignmentPipeline) {
  struct Schema {
    t::Try<t::Field<"id", v::Uint64>> id;
  } value;
  ASSERT_TRUE(hosq::decode_document_into<hosq::json::FastReader<>>(
                  value, R"({"id":1,"id":2})")
                  .is_ok());
  EXPECT_EQ(*value.id, 2U);
}

TEST(KeyedTypes, FieldKeepsCustomPipelineAndTryIdentity) {
  using Legacy = hosq::Elem<hosq::scan::scalar | hosq::decode::number<int> |
                                hosq::store::once,
                            hosq::encode::value>;
  using Before = hosq::Try<hosq::Entry<hosq::Key<"n">, Legacy>>;
  using After = t::Try<t::Field<"n", Legacy>>;
  static_assert(std::same_as<Before, After>);
  struct Schema {
    After n;
  } schema;
  ASSERT_TRUE(hosq::decode_document_into<hosq::msgpack::Reader<>>(
                  schema, std::string("\x81\xa1n\xcb\x40\x45\0\0\0\0\0\0", 12))
                  .is_ok());
  ASSERT_TRUE(*schema.n);
  EXPECT_EQ(**schema.n, 42);
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(schema), R"({"n":42})");
  EXPECT_EQ(
      hosq::decode_document_into<hosq::json::FastReader<>>(schema, R"({"n":1})")
          .code,
      hosq::ErrorCode::duplicate_member);
}
}  // namespace

TEST(FieldPresence, OptionalPolicyLeavesNullAcceptanceToValueCodec) {
  struct Schema {
    t::Field<"nil", v::Optional<v::Null>, t::allow_missing> nil;
  };
  Schema value;
  ASSERT_TRUE(
      hosq::decode_document_into<hosq::json::FastReader<>>(value, "{}").is_ok());
  EXPECT_FALSE(value.nil->has_value());
  ASSERT_TRUE(hosq::decode_document_into<hosq::json::FastReader<>>(
                  value, R"({"nil":null})")
                  .is_ok());
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(value), R"({"nil":null})");
}

TEST(FieldPresence, OmissionComposesWithTryAndCustomValueEncoder) {
  using NumberText = hosq::Elem<hosq::scan::scalar | hosq::decode::integer<int> |
                                    hosq::store::once,
                                hosq::encode::number<int> | hosq::encode::value>;
  struct Patch {
    t::Try<t::Uint64<"id">> id;
    t::Try<t::Field<"n", NumberText, t::omit_absent>> n;
    t::Optional<"note", v::String, t::omit_absent> note;
  } patch;
  using W = hosq::json::CompactWriter<>;
  ASSERT_TRUE(hosq::decode_document_into<hosq::json::FastReader<>>(
                  patch, R"({"note":"","id":7})")
                  .is_ok());
  EXPECT_EQ(encode<W>(patch), R"({"id":7,"note":""})");
  ASSERT_TRUE(
      hosq::decode_document_into<hosq::json::FastReader<>>(patch, R"({"n":0})")
          .is_ok());
  EXPECT_EQ(encode<W>(patch), R"({"id":7,"n":"0","note":""})");
}

namespace {
struct NonOptionalStorage {
  auto has_value() const -> bool { return false; }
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
TEST(FieldPresence, LegacyTryDoesNotOmitNonOptionalCustomStorage) {
  using Custom = hosq::Elem<hosq::step<ProduceNonOptional> | hosq::store::assign,
                            hosq::step<EncodeNonOptional> | hosq::encode::value>;
  struct Schema {
    hosq::Try<t::Field<"custom", Custom>> custom;
  };
  Schema value;
  EXPECT_EQ(encode<hosq::json::CompactWriter<>>(value), R"({"custom":42})");
}
}  // namespace
