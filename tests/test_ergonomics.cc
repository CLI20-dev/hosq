#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {
namespace t = hosq::types;

template <class S>
using ObjectValue =
    hosq::Elem<hosq::scan::object | hosq::decode::to<S> | hosq::store::assign,
               hosq::encode::value>;

struct Address {
  hosq::Field<"city", cursor_test::Text> city;
};

struct User {
  hosq::Field<"id", t::Uint64> id;
  hosq::Field<"ids", cursor_test::List<t::Uint64>> ids;
  hosq::Entry<hosq::Key<"address">, ObjectValue<Address>> address;
};

constexpr auto kJson = R"({"id":42,"ids":[1,2],"address":{"city":"Tokyo"}})";

TEST(Ergonomics, DereferenceAndArrowReachStorage) {
  ObjectValue<User> user;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(user, kJson).is_ok());

  EXPECT_EQ(*user->id, 42U);

  EXPECT_EQ(user->ids->size(), 2U);
  EXPECT_EQ(*user->address->city, "Tokyo");
}

struct WithNickname {
  hosq::Optional<"nickname", cursor_test::Text> nickname;
};

TEST(Ergonomics, OptionalFieldDereferencesToOptional) {
  WithNickname value;
  EXPECT_FALSE(*value.nickname);
  *value.nickname = "g";
  ASSERT_TRUE(value.nickname.has_value());
  EXPECT_EQ(*value.nickname, "g");
}

TEST(Ergonomics, MutationAndConstAccess) {
  ObjectValue<User> user;
  *user->id = 7;
  user->ids->push_back(3);
  *user->address->city = "Osaka";
  const auto& cuser = user;
  EXPECT_EQ(*cuser->id, 7U);
  EXPECT_EQ(cuser->ids->front(), 3U);
  EXPECT_EQ(*cuser->address->city, "Osaka");
  static_assert(std::same_as<decltype(*cuser->id), const std::uint64_t&>);
}

TEST(Ergonomics, ScalarElemArrow) {
  cursor_test::Text text;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(text, R"("abc")")
          .is_ok());
  EXPECT_EQ(text->size(), 3U);
}

TEST(Ergonomics, FieldLookupByKey) {
  ObjectValue<User> user;
  ASSERT_TRUE(
      hosq::detail::parse_value<hosq::json::FastReader<>>(user, kJson).is_ok());
  EXPECT_EQ(*hosq::field<"id">(user), 42U);
  EXPECT_EQ(*hosq::field<"city">(*hosq::field<"address">(user)), "Tokyo");
  EXPECT_EQ(*hosq::field<"city">(hosq::field<"address">(user)), "Tokyo");

  *hosq::field<"id">(user) = 10;
  const auto& cuser = user;
  EXPECT_EQ(*hosq::field<"id">(cuser), 10U);
  static_assert(std::same_as<decltype(hosq::field<"id">(user)),
                             hosq::Field<"id", t::Uint64>&>);
  static_assert(std::is_const_v<
                std::remove_reference_t<decltype(hosq::field<"id">(cuser))>>);

  std::tuple<hosq::Field<"a", t::Int32>, hosq::Field<"b", cursor_test::Text>>
      tup;
  *hosq::field<"a">(tup) = 5;
  EXPECT_EQ(*std::get<0>(tup), 5);
}

TEST(Ergonomics, KeyIsAString) {
  hosq::Field<"id", t::Uint64> id;
  const std::string_view key = hosq::key(id);
  EXPECT_EQ(key, "id");
  static_assert(hosq::key(id) == "id");
  static_assert(std::same_as<decltype(hosq::key(id)), std::string_view>);
}

TEST(Ergonomics, DynamicKeyIsReadableAndWritable) {
  hosq::Entry<cursor_test::Text, t::Int64> entry;
  hosq::key(entry) = "k";
  *entry = 3;
  const auto& centry = entry;
  EXPECT_EQ(hosq::key(centry), "k");
  EXPECT_EQ(*centry, 3);
}

struct Mixed {
  hosq::Field<"id", t::Uint64> id;
  hosq::Optional<"nickname", cursor_test::Text> nickname;
  hosq::Field<"name", cursor_test::Text> name;
};

TEST(Ergonomics, FieldLookupFindsRequiredAndOptionalEntries) {
  Mixed value;
  *hosq::field<"id">(value) = 5;
  *hosq::field<"nickname">(value) = "g";
  *hosq::field<"name">(value) = "Ada";
  EXPECT_EQ(*value.id, 5U);
  ASSERT_TRUE(hosq::field<"nickname">(value).has_value());
  EXPECT_EQ(*hosq::field<"nickname">(value), "g");
  EXPECT_EQ(hosq::key(hosq::field<"name">(value)), "name");
  static_assert(std::same_as<decltype(hosq::field<"id">(value)),
                             hosq::Field<"id", t::Uint64>&>);
}

TEST(Ergonomics, FieldLookupOnEntryAndTuple) {
  ObjectValue<Address> address;
  *address->city = "Kyoto";
  EXPECT_EQ(*hosq::field<"city">(address), "Kyoto");

  const std::tuple<hosq::Field<"a", t::Int32>,
                   hosq::Field<"b", cursor_test::Text>>
      tup{};
  static_assert(
      std::is_const_v<std::remove_reference_t<decltype(hosq::field<"b">(tup))>>);
}

}  // namespace
