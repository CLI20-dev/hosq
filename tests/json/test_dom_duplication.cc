#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;
using Reader = json::Reader<>;
using StrictReader = json::Reader<json::ParseOption().check_duplication(true)>;

TEST(JsonDomDuplication, DefaultRetainsOrderAndLookupFindsFirst) {
  for (bool borrow : {false, true}) {
    std::string input = R"({"a":1,"b":3,"\u0061":2,"a":4})";
    Dom doc;
    auto err = borrow ? hosq::detail::parse_value<Reader>(doc, input.data(),
                                                          input.size())
                      : hosq::detail::parse_value<Reader>(doc, input);
    ASSERT_FALSE(err);
    if (!borrow) input.clear();
    EXPECT_EQ(doc.size(), 4u);
    EXPECT_EQ(doc.view()["a"], 1);
    doc.compact();
    std::string out;
    ASSERT_FALSE(dump<json::CompactWriter<>>(doc, out));
    EXPECT_EQ(out, R"({"a":1,"b":3,"a":2,"a":4})");
  }
}

TEST(JsonDomDuplication, StrictReplacementPreservesValueAndDiagnostic) {
  for (std::string wire :
       {R"({"a":1,"\u0061":2})", R"({"a":1,"a":2})", R"({"a":{"":1,"":2}})",
        R"({"a":[{"\u0000":1,"\u0000":2}]})", R"({"\uD83D\uDE00":1,"😀":2})"}) {
    Dom reference;
    auto expected = hosq::detail::parse_value<
        json::detail::DuplicateCheckingReader<json::SimpleReader>>(reference,
                                                                   wire);
    ASSERT_EQ(expected.code, ErrorCode::duplicate_member);
    for (bool borrow : {false, true}) {
      Dom doc{32};
      ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, R"({"keep":42})"));
      auto err = borrow ? hosq::detail::parse_value<StrictReader>(
                              doc, wire.data(), wire.size())
                        : hosq::detail::parse_value<StrictReader>(doc, wire);
      EXPECT_EQ(err.code, expected.code);
      EXPECT_EQ(err.offset, expected.offset);
      EXPECT_EQ(err.path, expected.path);
      EXPECT_EQ(err.detail, expected.detail);
      EXPECT_EQ(doc.view()["keep"], 42);
    }
  }
}

TEST(JsonDomDuplication, BothPoliciesPropagateIntoDomCapture) {
  const std::string_view wire = R"([{"x":0,"x":1}])";
  Elem<decode::dom_with_depth<3> | store::assign, encode::dom> plain;
  Elem<decode::dom_with_depth<3> | store::assign, encode::dom> checked;
  ASSERT_FALSE(hosq::detail::decode_into<Reader>(plain, wire));
  EXPECT_EQ(plain.value()[0].size(), 2u);
  EXPECT_EQ(hosq::detail::decode_into<StrictReader>(checked, wire).code,
            ErrorCode::duplicate_member);
  EXPECT_EQ(hosq::detail::decode_into<
                json::detail::DuplicateCheckingReader<json::SimpleReader>>(
                checked, wire)
                .code,
            ErrorCode::duplicate_member);
}

TEST(JsonDomDuplication, RepeatedObjectAndRecordPathsRespectPolicy) {
  for (const std::string row : {R"({"a":1,"a":2})", R"({"b":"x","b":"y"})"}) {
    std::string input = "[";
    for (int i = 0; i < 1500; ++i) input += row + ",";
    input += row + "]";
    Dom doc;
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, input));
    EXPECT_EQ(doc[1500].size(), 2u);
    std::string out;
    ASSERT_FALSE(dump<json::CompactWriter<>>(doc, out));
    EXPECT_EQ(out, input);
    auto err = hosq::detail::parse_value<StrictReader>(doc, input);
    EXPECT_EQ(err.code, ErrorCode::duplicate_member);
    EXPECT_EQ(doc.size(), 1501u);
  }
}

TEST(JsonDomDuplication, IgnoringDuplicatesStillValidatesLaterMembers) {
  for (std::string bad :
       {R"({"a":1,"a":"\uD800"})", R"({"a":1,"a":01})", R"({"a":1,"a":"\q"})",
        "{\"a\":1,\"a\":\"\xc0\xaf\"}"}) {
    Dom doc;
    EXPECT_TRUE(hosq::detail::parse_value<Reader>(doc, bad));
    EXPECT_TRUE(hosq::detail::parse_value<Reader>(doc, bad.data(), bad.size()));
  }
}

TEST(JsonDomDuplication, ExplicitJitPolicyAndLateDuplicates) {
  for (const auto size : {65535u, 65536u, 1048511u, 1048512u, 1048576u}) {
    std::string input = R"({"x":1,"y":")";
    const std::string tail = R"(","\u0078":2})";
    input.resize(size + 1 - tail.size(), 'z');
    input += tail;
    // Comparing the borrowed DOM can materialize an escaped key in place.
    auto wire = input;
    Dom owned, borrowed;
    ASSERT_FALSE(
        (hosq::detail::parse_value<json::Reader<json::ParseOption().jit(false)>>(
            owned, input)));
    ASSERT_FALSE(
        (hosq::detail::parse_value<json::Reader<json::ParseOption().jit(false)>>(
            borrowed, wire.data(), wire.size())));
    EXPECT_EQ(owned.size(), 3u);
    EXPECT_EQ(owned, borrowed);
    Dom checked;
    EXPECT_EQ((hosq::detail::parse_value<StrictReader>(checked, input)).code,
              ErrorCode::duplicate_member);
    EXPECT_EQ((hosq::detail::parse_value<StrictReader>(checked, input.data(),
                                                       input.size()))
                  .code,
              ErrorCode::duplicate_member);
  }
}

TEST(JsonDomDuplication, EqualityPairsOccurrencesWhenKeysAreReordered) {
  Dom a, b;
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(a, R"({"a":1,"b":2,"a":3})"));
  ASSERT_FALSE(
      hosq::detail::parse_value<Reader>(b, R"({"b":2,"a":1,"\u0061":3})"));
  EXPECT_EQ(a, b);
  EXPECT_EQ(b, a);
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(b, R"({"b":2,"a":3,"a":1})"));
  EXPECT_NE(a, b);
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(a, R"({"a":1,"a":1})"));
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(b, R"({"a":1,"b":1})"));
  EXPECT_NE(a, b);
  EXPECT_NE(b, a);
}

TEST(JsonDomDuplication, IndependentParentAndChildKeyOrders) {
  // Colliding initials and identical prefixes must still compare in full.
  const std::string a =
      R"({"item":1,"items":[{"code":2,"cost":3,"id":"あ"}],"flag":false})";
  const std::string b =
      R"({"items":[{"code":4,"cost":5,"id":"x"}],"flag":true,"item":2})";
  const std::string c =
      R"({"item":3,"items":[{"cost":6,"id":"y","code":7}],"flag":false})";
  const std::string e = R"({"flag":true,"item":4,"items":[]})";
  const std::string f =
      R"({"flag":true,"items":[{"id":"z","cost":8,"code":9}],"item":5})";
  std::string input = "[" + a;
  for (int i = 0; i < 24; ++i) input += "," + b + "," + c + "," + e + "," + f;
  input += R"(,{"item":6,"items":[{"code":true}],"new":null}])";
  for (bool borrow : {false, true}) {
    auto wire = input;
    Document<> doc(2);
    if (borrow) {
      wire.resize(wire.size() + hosq::Document<>::padding_bytes);
      doc.borrow(wire, wire.size() - hosq::Document<>::padding_bytes);
    } else
      doc.assign(wire);
    ASSERT_FALSE(parse<StrictReader>(doc));
    std::string out;
    ASSERT_FALSE(dump<json::CompactWriter<>>(*doc, out));
    EXPECT_EQ(out, input);
    doc->compact();
    out.clear();
    ASSERT_FALSE(dump<json::CompactWriter<>>(*doc, out));
    EXPECT_EQ(out, input);
  }
}

TEST(JsonDomDuplication, ReorderedRecordMissesResumeAtTheOriginalRow) {
  const std::string prefix =
      R"([{"id":0,"rows":[{"a":1,"b":2}]},{"rows":[{"b":3,"a":4}],"id":1},)";
  for (const auto* row : {R"({"rows":[{"b":5,"b":6}],"id":2})",
                          R"({"rows":[{"b":5,"\u0062":6}],"id":2})",
                          R"({"rows":[],"rows":[{"b":5,"a":6}]})"}) {
    auto text = prefix + row + "]";
    Document<> doc;
    doc.assign(text);
    EXPECT_EQ(parse<StrictReader>(doc).code, ErrorCode::duplicate_member);
    doc.assign(text);
    ASSERT_FALSE(parse<Reader>(doc));
    EXPECT_EQ(doc.view().size(), 3u);
  }
  for (const auto* row : {R"({"rows":[{"b":5,"a":01}],"id":2})",
                          R"({"rows":[{"b":5,"a":6},],"id":2})",
                          R"({"rows":[{"b":5,"a":6}],"id":2,})"}) {
    auto text = prefix + row + "]";
    Document<> doc;
    doc.assign(text);
    EXPECT_TRUE(parse<Reader>(doc));
    EXPECT_FALSE(doc);
  }
}

TEST(JsonDomDuplication, NestedDelimiterHintsDoNotSplitStringsOrNumbers) {
  // The second row permutes the child keys. A brace or comma in a string
  // can appear before the real separator in the first 64 bytes.
  const std::string first = R"({"items":[{"text":"ok","n":1}]})";
  const std::string second = R"({"items":[{"n":2,"text":"ok"}]})";
  for (int width : {0, 1, 14, 15, 16, 31, 32, 44, 45, 46, 62, 63, 64, 65, 80}) {
    auto text = std::string(width, 'x') + R"(,}\"界)";
    auto input = "[" + first + "," + second + R"(,{"items":[{"n":0,"text":")" +
                 text +
                 R"("},{"text":"x","n":99999},{"n":100000,"text":"y"},)"
                 R"({"n":-25,"text":"z"},{"n":123456789012345678,"text":"u"}]})"
                 "," +
                 second + "]";
    for (bool borrow : {false, true}) {
      Document<> doc(1);
      auto wire = input;
      if (borrow) {
        wire.resize(wire.size() + hosq::Document<>::padding_bytes);
        doc.borrow(wire, wire.size() - hosq::Document<>::padding_bytes);
      } else
        doc.assign(wire);
      ASSERT_FALSE(parse<StrictReader>(doc)) << width;
      std::string out;
      ASSERT_FALSE(dump<json::CompactWriter<>>(*doc, out));
      EXPECT_EQ(out, input);
    }
  }
}

}  // namespace
