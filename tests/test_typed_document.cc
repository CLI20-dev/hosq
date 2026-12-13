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
      decode_document_into<json::SimpleReader>(integer, "1 true").is_ok());
  EXPECT_FALSE(
      decode_document_into<json::FastReader<>>(integer, "1 true").is_ok());
  EXPECT_FALSE(decode_document_into<msgpack::Reader<>>(
                   integer, std::string("\x01\x02", 2))
                   .is_ok());

  struct Document {
    hosq::Field<"v", types::Int<>> v;
  } object;

  const std::string bson("\x0c\0\0\0\x10v\0\x01\0\0\0\0", 12);
  ASSERT_TRUE(decode_document_into<bson::Reader<>>(object, bson).is_ok());
  object = {};
  EXPECT_FALSE(
      decode_document_into<bson::Reader<>>(object, bson + bson).is_ok());
  EXPECT_FALSE(decode_document_into<toml::Reader<>>(object, "[]").is_ok());
}

TEST(TypedDocument, CompleteScalarAndNestedContainersConsumeOneDocument) {
  types::Int<> integer;
  EXPECT_TRUE(
      decode_document_into<json::SimpleReader>(integer, "1 \n\t").is_ok());
  EXPECT_TRUE(
      decode_document_into<json::FastReader<>>(integer, "1 \n\t").is_ok());
  EXPECT_TRUE(
      decode_document_into<msgpack::Reader<>>(integer, std::string("\x01", 1))
          .is_ok());
  types::Vector<types::Vector<types::Int<>>> arrays;
  ASSERT_TRUE(
      decode_document_into<json::SimpleReader>(arrays, "[[1],[2,3]]").is_ok());
  EXPECT_EQ(arrays.value().size(), 2u);
  EXPECT_FALSE(
      decode_document_into<json::SimpleReader>(arrays, "[[1]] []").is_ok());
}

TEST(TypedDocument, DecodeNestedLeavesFollowingArrayElementAvailable) {
  json::SimpleReader reader;
  json::SimpleReader::state_type state;
  reader.reset(state, "[1,2]");
  ASSERT_TRUE(reader.next_token(state));
  ASSERT_TRUE(reader.next_token(state));
  types::Int<> first;
  ASSERT_TRUE(
      Decoder<json::SimpleReader>::decode_nested(first, reader, state).is_ok());
  EXPECT_EQ(first.value(), 1);
  ASSERT_TRUE(reader.next_token(state));
  types::Int<> second;
  ASSERT_TRUE(
      Decoder<json::SimpleReader>::decode_nested(second, reader, state).is_ok());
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
    hosq::Optional<"label", types::OwnedString> label;
  } first;

  struct Second {
    hosq::Optional<"enabled", types::Bool> enabled;
    Field value;
  } second;

  ASSERT_TRUE(
      decode_document_into<Reader>(first, R"({"label":"first","value":11})")
          .is_ok());
  ASSERT_TRUE(
      decode_document_into<Reader>(second, R"({"value":22,"enabled":true})")
          .is_ok());
  EXPECT_EQ(*first.value, 11);
  EXPECT_EQ(*second.value, 22);
  EXPECT_EQ(decode_document_into<Reader>(second, R"({"value":"bad"})").code,
            ErrorCode::type_mismatch);
  // A failed decode of another schema must not retain its field or state.
  ASSERT_TRUE(decode_document_into<Reader>(first, R"({"value":33})").is_ok());
  EXPECT_EQ(*first.value, 33);
  EXPECT_EQ(decode_document_into<Reader>(first, R"({"unknown":0})").code,
            ErrorCode::unknown_member);
}

TEST(TypedDocument, SharedFieldHandlersBindEachSchemaIndependently) {
  check_shared_field_handlers<json::SimpleReader>();
  check_shared_field_handlers<json::FastReader<>>();
}

}  // namespace
