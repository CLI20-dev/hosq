#include <gtest/gtest.h>

#include <string_view>

#include "hosq/format/json/simple_reader.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;

TEST(SimpleReaderRootDelimiters, RootScalarLeavesSuffixForNextToken) {
  for (auto text : {"1]", "null}", "true,", "1 ]", "null\t}", "true\n,"}) {
    json::SimpleReader reader;
    json::SimpleReader::state_type state;
    reader.reset(state, text);
    ASSERT_TRUE(reader.next_token(state)) << text;
    EXPECT_EQ(reader.current_token(state).type, TokenType::Scalar);
    EXPECT_FALSE(reader.next_token(state)) << text;
    EXPECT_EQ(reader.error(state).code, ErrorCode::unexpected_token);
  }
}

TEST(SimpleReaderRootDelimiters, PrefixDecodingAndStrictDocuments) {
  for (auto text : {"1]", "1}", "1,", "1 ]", "1\t}", "1\n,"}) {
    types::Int<> value;
    EXPECT_TRUE(
        hosq::detail::decode_into<json::SimpleReader>(value, text).is_ok())
        << text;
    EXPECT_EQ(value.value(), 1);
    EXPECT_FALSE(
        hosq::detail::parse_value<json::SimpleReader>(value, text).is_ok())
        << text;
  }
  for (auto text : {"null}", "null }"}) {
    types::Null value;
    EXPECT_TRUE(
        hosq::detail::decode_into<json::SimpleReader>(value, text).is_ok())
        << text;
    EXPECT_FALSE(
        hosq::detail::parse_value<json::SimpleReader>(value, text).is_ok())
        << text;
  }
  for (auto text : {"true,", "true ,"}) {
    types::Bool value;
    EXPECT_TRUE(
        hosq::detail::decode_into<json::SimpleReader>(value, text).is_ok())
        << text;
    EXPECT_TRUE(value.value());
    EXPECT_FALSE(
        hosq::detail::parse_value<json::SimpleReader>(value, text).is_ok())
        << text;
  }
}

TEST(SimpleReaderRootDelimiters, NestedAndCompleteDocumentsRemainValid) {
  cursor_test::List<types::Int<>> array;
  EXPECT_TRUE(
      hosq::detail::parse_value<json::SimpleReader>(array, "[1,2,3]").is_ok());
  EXPECT_EQ(array.value().size(), 3u);

  struct Record {
    hosq::Field<"x", types::Int<>> x;
  } record;

  EXPECT_TRUE(hosq::detail::parse_value<json::SimpleReader>(record, "{\"x\":1}")
                  .is_ok());
  EXPECT_EQ(*record.x, 1);
  types::Int<> integer;
  EXPECT_TRUE(
      hosq::detail::parse_value<json::SimpleReader>(integer, "1 \n").is_ok());
}

TEST(SimpleReaderRootDelimiters, DomAssignmentDiagnosticReplayIsSafe) {
  for (auto text : {"1]", "null}", "true,", "1 ]", "null\t}", "true\n,"}) {
    Elem<decode::dom | store::assign, encode::dom> dom;
    EXPECT_FALSE(
        hosq::detail::parse_value<json::SimpleReader>(dom, text).is_ok())
        << text;
  }
}

}  // namespace
