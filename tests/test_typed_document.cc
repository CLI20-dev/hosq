#include <gtest/gtest.h>

#include <string>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;

TEST(TypedDocument, TopLevelRejectsTrailingValuesAcrossFormats) {
  types::Int<> integer;
  EXPECT_FALSE(
      hosq::detail::parse_value<json::SimpleReader>(integer, "1 true").is_ok());
  EXPECT_FALSE(
      hosq::detail::parse_value<json::FastReader<>>(integer, "1 true").is_ok());
  EXPECT_FALSE(hosq::detail::parse_value<msgpack::Reader<>>(
                   integer, std::string("\x01\x02", 2))
                   .is_ok());

  struct Document {
    hosq::Field<"v", types::Int<>> v;
  } object;

  const std::string bson("\x0c\0\0\0\x10v\0\x01\0\0\0\0", 12);
  ASSERT_TRUE(hosq::detail::parse_value<bson::Reader<>>(object, bson).is_ok());
  object = {};
  EXPECT_FALSE(
      hosq::detail::parse_value<bson::Reader<>>(object, bson + bson).is_ok());
  EXPECT_FALSE(hosq::detail::parse_value<toml::Reader<>>(object, "[]").is_ok());
}

TEST(TypedDocument, CompleteScalarAndNestedContainersConsumeOneDocument) {
  types::Int<> integer;
  EXPECT_TRUE(
      hosq::detail::parse_value<json::SimpleReader>(integer, "1 \n\t").is_ok());
  EXPECT_TRUE(
      hosq::detail::parse_value<json::FastReader<>>(integer, "1 \n\t").is_ok());
  EXPECT_TRUE(hosq::detail::parse_value<msgpack::Reader<>>(
                  integer, std::string("\x01", 1))
                  .is_ok());
  Document<types::Array<types::Array<types::Int<>>>> arrays;
  arrays.assign("[[1],[2,3]]");
  ASSERT_FALSE(parse<json::SimpleReader>(arrays));
  EXPECT_EQ(arrays->value().size(), 2u);
  arrays.assign("[[1]] []");
  EXPECT_TRUE(parse<json::SimpleReader>(arrays));
}

TEST(TypedDocument, DecodeNestedLeavesFollowingArrayElementAvailable) {
  json::SimpleReader reader;
  json::SimpleReader::state_type state;
  reader.reset(state, "[1,2]");
  ASSERT_TRUE(reader.next_token(state));
  ASSERT_TRUE(reader.next_token(state));
  types::Int<> first;
  ASSERT_TRUE(hosq::detail::Decoder<json::SimpleReader>::decode_nested(
                  first, reader, state)
                  .is_ok());
  EXPECT_EQ(first.value(), 1);
  ASSERT_TRUE(reader.next_token(state));
  types::Int<> second;
  ASSERT_TRUE(hosq::detail::Decoder<json::SimpleReader>::decode_nested(
                  second, reader, state)
                  .is_ok());
  EXPECT_EQ(second.value(), 2);
  ASSERT_TRUE(reader.next_token(state));
  EXPECT_EQ(reader.current_token(state).type, TokenType::ArrayEnd);
}

// These schemas share the exact same field type at different tuple positions.
// Its handler specialization must still bind the current field and decode state.
template <class Reader>
auto check_shared_field_handlers() -> void {
  using Field = hosq::Optional<"value", types::Int64>;

  struct First {
    Field value;
    hosq::Optional<"label", types::String> label;
  };

  Document<First> first;

  struct Second {
    hosq::Optional<"enabled", types::Bool> enabled;
    Field value;
  };

  Document<Second> second;

  first.assign(R"({"label":"first","value":11})");
  ASSERT_FALSE(parse<Reader>(first));
  second.assign(R"({"value":22,"enabled":true})");
  ASSERT_FALSE(parse<Reader>(second));
  EXPECT_EQ(*first->value, 11);
  EXPECT_EQ(*second->value, 22);
  second.assign(R"({"value":"bad"})");
  EXPECT_EQ(parse<Reader>(second).code, ErrorCode::type_mismatch);
  first.assign(R"({"value":33})");
  ASSERT_FALSE(parse<Reader>(first));
  EXPECT_EQ(*first->value, 33);
  first.assign(R"({"unknown":0})");
  EXPECT_EQ(parse<Reader>(first).code, ErrorCode::unknown_member);
}

TEST(TypedDocument, SharedFieldHandlersBindEachSchemaIndependently) {
  check_shared_field_handlers<json::SimpleReader>();
  check_shared_field_handlers<json::FastReader<>>();
}

}  // namespace
