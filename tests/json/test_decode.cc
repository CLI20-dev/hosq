#include <gtest/gtest.h>

#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

using namespace std::string_view_literals;
using namespace hosq;

namespace {

using StringValue = Elem<scan::scalar | decode::string_view | store::assign, noop_encoder>;

using StringOnceValue = Elem<scan::scalar | decode::string_view | store::once, noop_encoder>;

template <class T>
using NumberValue = Elem<scan::scalar | decode::detail::number<T> | store::assign, noop_encoder>;

template <class T>
using NumberOnceValue = Elem<scan::scalar | decode::detail::number<T> | store::once, noop_encoder>;

template <class T>
using NumberFirstWinsValue =
    Elem<scan::scalar | decode::detail::number<T> | store::first_wins, noop_encoder>;

struct Person {
  Entry<Key<"name">, StringValue> name;
  Entry<Key<"id">, NumberValue<int>> id;
};

struct PersonWithAge {
  Entry<Key<"name">, StringValue> name;
  Entry<Key<"age">, NumberValue<int>> age;
};

struct OnlyId {
  Entry<Key<"id">, NumberValue<int>> id;
};

struct OnlyX {
  Entry<Key<"x">, NumberValue<int>> x;
};

struct OnlyV {
  Entry<Key<"v">, NumberValue<int>> v;
};

struct OnlyMsg {
  Entry<Key<"msg">, StringValue> msg;
};

struct OnlyRatio {
  Entry<Key<"ratio">, NumberValue<double>> ratio;
};

struct OnceId {
  Entry<Key<"id">, NumberOnceValue<int>> id;
};

struct FirstWinsId {
  Entry<Key<"id">, NumberFirstWinsValue<int>> id;
};

}  // namespace

TEST(DecodeJsonTest, StringAndIntFields) {
  auto json = Person{};

  const auto result =
      hosq::detail::decode_into<hosq::json::Reader<>>(json, R"({"name":"John","id":123})"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(*json.name, "John"sv);
  EXPECT_EQ(*json.id, 123);
}

TEST(DecodeJsonTest, FieldsInReverseOrder) {
  auto json = PersonWithAge{};

  const auto result =
      hosq::detail::decode_into<hosq::json::Reader<>>(json, R"({"age":30,"name":"Alice"})"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(*json.name, "Alice"sv);
  EXPECT_EQ(*json.age, 30);
}

TEST(DecodeJsonTest, RejectsUnknownFields) {
  auto json = OnlyId{};

  const auto result =
      hosq::detail::decode_into<hosq::json::Reader<>>(json, R"({"name":"ignored","id":42})"sv);

  ASSERT_FALSE(result.is_ok());
  EXPECT_EQ(result.code, ErrorCode::unknown_member);
  EXPECT_EQ(result.kind(), ErrorKind::schema);
  EXPECT_EQ(result.detail, "no declared key matches object member"sv);
}

TEST(DecodeJsonTest, WrongTopLevelTypeErrors) {
  auto json = OnlyV{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(json, "[1,2,3]"sv);

  ASSERT_FALSE(result.is_ok());
  EXPECT_EQ(result.code, ErrorCode::type_mismatch);
  EXPECT_EQ(result.detail, "expected object for named fields"sv);
}

TEST(DecodeJsonTest, SingleStringField) {
  auto json = OnlyMsg{};

  const auto result =
      hosq::detail::decode_into<hosq::json::Reader<>>(json, R"({"msg":"hello world"})"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(*json.msg, "hello world"sv);
}

TEST(DecodeJsonTest, FloatField) {
  auto json = OnlyRatio{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(json, R"({"ratio":3.14})"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_DOUBLE_EQ(*json.ratio, 3.14);
}

TEST(DecodeJsonTest, OnceRejectsDuplicateMembers) {
  auto json = OnceId{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(json, R"({"id":1,"id":2})"sv);

  ASSERT_FALSE(result.is_ok());
  EXPECT_EQ(result.code, ErrorCode::duplicate_member);
  EXPECT_EQ(result.detail, "store::once already has a value"sv);

  EXPECT_EQ(*json.id, 1);
}

TEST(DecodeJsonTest, FirstWinsKeepsFirstDuplicateMember) {
  auto json = FirstWinsId{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(json, R"({"id":1,"id":2})"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_TRUE(json.id->has_value());
  EXPECT_EQ(*json.id, 1);
}
