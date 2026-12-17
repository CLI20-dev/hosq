#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "hosq/format/json/reader.hh"

using namespace std::string_view_literals;

namespace {

using TT = hosq::TokenType;
using JTC = hosq::JsonTokenContext;
using EC = hosq::ErrorCode;

struct TokInfo {
  hosq::TokenType type;
  hosq::JsonTokenContext context{JTC::none};

  auto operator==(const TokInfo&) const -> bool = default;
};

constexpr TokInfo OB = {.type = TT::ObjectBegin, .context = JTC::none};
constexpr TokInfo OE = {.type = TT::ObjectEnd, .context = JTC::none};
constexpr TokInfo AB = {.type = TT::ArrayBegin, .context = JTC::none};
constexpr TokInfo AE = {.type = TT::ArrayEnd, .context = JTC::none};
constexpr TokInfo SBs = {.type = TT::Scalar, .context = JTC::string};
constexpr TokInfo SBl = {.type = TT::Scalar, .context = JTC::literal};
constexpr TokInfo END = {.type = TT::End, .context = JTC::none};

using TokenSeq = std::vector<TokInfo>;
using ReadResult = std::variant<TokenSeq, hosq::Error>;

template <class Reader>
static auto read_all(std::string_view input) -> ReadResult {
  Reader r;
  typename Reader::state_type s;

  r.reset(s, input);
  TokenSeq seq;
  for (;;) {
    if (!r.next_token(s)) return r.error(s);

    const auto& tok = r.current_token(s);
    const auto ctx = static_cast<JTC>(tok.context);
    seq.push_back({tok.type, ctx});

    switch (tok.type) {
      case TT::End:
        return seq;
      case TT::ObjectBegin:
      case TT::ArrayBegin:
      case TT::Scalar:
      case TT::ObjectEnd:
      case TT::ArrayEnd:
        break;
      case TT::Error:
        return r.error(s);
    }
  }
}

static void expect_seq(std::string_view input, TokenSeq expected) {
  SCOPED_TRACE(std::string(input));
  expected.push_back(END);
  auto result = read_all<hosq::json::Reader<>>(input);
  ASSERT_TRUE(std::holds_alternative<TokenSeq>(result))
      << "Expected success, got error code " << static_cast<int>(std::get<hosq::Error>(result).code)
      << " at offset " << std::get<hosq::Error>(result).offset;
  EXPECT_EQ(std::get<TokenSeq>(result), expected);
}

static void expect_error(std::string_view input, EC code,
                         std::size_t offset = std::string_view::npos, std::string_view detail = {}) {
  SCOPED_TRACE(std::string(input));
  auto result = read_all<hosq::json::Reader<>>(input);
  ASSERT_TRUE(std::holds_alternative<hosq::Error>(result));
  const auto& err = std::get<hosq::Error>(result);
  EXPECT_EQ(err.code, code);
  if (offset != std::string_view::npos) EXPECT_EQ(err.offset, offset);
  if (!detail.empty()) EXPECT_EQ(err.detail, detail);
}

}  // namespace

TEST(ReaderJsonTest, TopLevelScalars) {
  expect_seq(R"("hello")", {SBs});
  expect_seq(R"("")", {SBs});
  expect_seq("42", {SBl});
  expect_seq("-7", {SBl});
  expect_seq("3.14", {SBl});
  expect_seq("true", {SBl});
  expect_seq("false", {SBl});
  expect_seq("null", {SBl});
}

TEST(ReaderJsonTest, EmptyContainers) {
  expect_seq("[]", {AB, AE});
  expect_seq("[   ]", {AB, AE});
  expect_seq("[\t\n]", {AB, AE});
  expect_seq("{}", {OB, OE});
  expect_seq("{  }", {OB, OE});
}

TEST(ReaderJsonTest, Arrays) {
  expect_seq(R"(["hello"])", {AB, SBs, AE});
  expect_seq(R"(["a","b","c"])", {AB, SBs, SBs, SBs, AE});
  expect_seq("[1,2,3]", {AB, SBl, SBl, SBl, AE});
  expect_seq(R"(["x",1,true,null])", {AB, SBs, SBl, SBl, SBl, AE});
}

TEST(ReaderJsonTest, Objects) {
  expect_seq(R"({"k":"v"})", {OB, SBs, SBs, OE});
  expect_seq(R"({"n":42})", {OB, SBs, SBl, OE});
  expect_seq(R"({"ok":true})", {OB, SBs, SBl, OE});
  expect_seq(R"({"x":null})", {OB, SBs, SBl, OE});
  expect_seq(R"({"a":"1","b":"2","c":"3"})", {OB, SBs, SBs, SBs, SBs, SBs, SBs, OE});
}

TEST(ReaderJsonTest, EmptyChildren) {
  expect_seq(R"({"foobar":[]})", {OB, SBs, AB, AE, OE});
  expect_seq(R"({"foobar":[  ]})", {OB, SBs, AB, AE, OE});
  expect_seq(R"({"foo":{}})", {OB, SBs, OB, OE, OE});
  expect_seq("[{}]", {AB, OB, OE, AE});
  expect_seq("[[]]", {AB, AB, AE, AE});
  expect_seq("[  [  ]  ]", {AB, AB, AE, AE});
  expect_seq(R"({"a":[],"b":{}})", {OB, SBs, AB, AE, SBs, OB, OE, OE});
}

TEST(ReaderJsonTest, NestedContainers) {
  expect_seq(R"({"a":{"b":{"c":{"d":{"e":"val"}}}}})",
             {OB, SBs, OB, SBs, OB, SBs, OB, SBs, OB, SBs, SBs, OE, OE, OE, OE, OE});
  expect_seq("[[[[[\"v\"]]]]]", {AB, AB, AB, AB, AB, SBs, AE, AE, AE, AE, AE});
  expect_seq(R"({"a":[{"b":[[],{}]}]})", {OB, SBs, AB, OB, SBs, AB, AB, AE, OB, OE, AE, OE, AE, OE});
}

TEST(ReaderJsonTest, LargeComplexJson) {
  expect_seq(
      R"({"name":"Alice","scores":[1,2,3],"meta":{"active":true,"tags":[],"info":{"x":42,"y":null}}})",
      {
          OB,  SBs, SBs,                // "name":"Alice"
          SBs, AB,  SBl, SBl, SBl, AE,  // "scores":[1,2,3]
          SBs, OB,                      // "meta":{
          SBs, SBl,                     //   "active":true
          SBs, AB,  AE,                 //   "tags":[]
          SBs, OB,                      //   "info":{
          SBs, SBl,                     //     "x":42
          SBs, SBl,                     //     "y":null
          OE,                           //   }
          OE,                           // }
          OE,
      });
}

TEST(ReaderJsonTest, Whitespace) {
  expect_seq("   42", {SBl});
  expect_seq("42   ", {SBl});
  expect_seq("  { }  ", {OB, OE});
}

TEST(ReaderJsonTest, EmptyInput) {
  expect_error("", EC::unexpected_eof, 0, "expected JSON value");
  expect_error("   ", EC::unexpected_eof, 3);
}

TEST(ReaderJsonTest, UnexpectedDelimiters) {
  expect_error(",,", EC::unexpected_token, 0);
  expect_error("::", EC::unexpected_token, 0);
  expect_error("{{", EC::unexpected_token, 1);
  expect_error(",", EC::unexpected_token, 0);
  expect_error(": :", EC::unexpected_token, 0);
  expect_error("{  {", EC::unexpected_token, 3);
}

TEST(ReaderJsonTest, TrailingData) {
  expect_error("{}a", EC::trailing_data, 2, "non-whitespace data after root value");
  expect_error("{   }a", EC::trailing_data, 5);
  expect_error("{},", EC::trailing_data, 2);
}

TEST(ReaderJsonTest, MismatchedBrackets) {
  expect_error(R"({"a":[})", EC::unexpected_token, 6);
  expect_error(R"({"a":{])", EC::unexpected_token, 6);
  expect_error("}", EC::unexpected_token, 0);
  expect_error("]", EC::unexpected_token, 0);
  expect_error("[}", EC::unexpected_token, 1);
  expect_error("{]", EC::unexpected_token, 1);
}

TEST(ReaderJsonTest, InvalidSeparators) {
  expect_error(R"(["a":"b"])", EC::unexpected_token, 4);
  expect_error(R"({"k","v"})", EC::unexpected_token, 4);
  expect_error(R"({"k" "v"})", EC::unexpected_token, 5);
  expect_error(R"({"value":638 472})", EC::unexpected_token, 13);
  expect_error(R"({"k"::"v"})", EC::unexpected_token, 5);
  expect_error(R"({"v"})", EC::unexpected_token, 4);
  expect_error("[,]", EC::unexpected_token, 1);
  expect_error("[:]", EC::unexpected_token, 1);
}

TEST(ReaderJsonTest, TruncatedContainers) {
  expect_error(R"({"k":"v")", EC::unexpected_eof);
  expect_error("[1,2", EC::unexpected_eof);
  expect_error(R"({"a":{"b":1})", EC::unexpected_eof);
}

TEST(FastReaderError, DepthLimitExceededObject) {
  auto result = read_all<hosq::json::FastReader<2>>(R"({"a":{"b":{"c":1}}})");
  ASSERT_TRUE(std::holds_alternative<hosq::Error>(result));
  const auto& err = std::get<hosq::Error>(result);
  EXPECT_EQ(err.code, EC::depth_limit_exceeded);
  EXPECT_EQ(err.kind(), hosq::ErrorKind::limit);
  EXPECT_EQ(err.detail, "fast reader container depth limit"sv);
}

TEST(FastReaderError, DepthLimitExceededArray) {
  auto result = read_all<hosq::json::FastReader<2>>("[[[1]]]");
  ASSERT_TRUE(std::holds_alternative<hosq::Error>(result));
  const auto& err = std::get<hosq::Error>(result);
  EXPECT_EQ(err.code, EC::depth_limit_exceeded);
  EXPECT_EQ(err.detail, "fast reader container depth limit"sv);
}
