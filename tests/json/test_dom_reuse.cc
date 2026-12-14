#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/hosq.hh"

namespace {

using StrictReader =
    hosq::json::Reader<hosq::json::enable<hosq::json::check_duplication> |
                       hosq::json::disable<hosq::json::jit>>;
using NoJitReader = hosq::json::Reader<hosq::json::disable<hosq::json::jit>>;

using namespace hosq;

auto wide_object() -> std::string {
  std::string row = "{";
  for (int i = 0; i < 32; ++i)
    row += "\"field" + std::to_string(i) + "\":" + std::to_string(i) + ",";
  row += R"("n\u006fte":"東京\nend","children":[{},[],[1,2.5,null,false]],)";
  row += R"("id":18446744073709551615,"min":-9223372036854775808})";
  return row;
}

// The input length selects the indexed copy loop on supported machines.
auto wide_array_prefix(const std::string& row) -> std::string {
  std::string input = "[";
  for (int i = 0; i < 180; ++i) input += row + ",";
  return input;
}

TEST(JsonDomReuse, RelocatesChildLinksAndIndependentDeferredStrings) {
  const auto row = wide_object();
  // The source ends one parent. The copy precedes a sibling in another.
  auto input = wide_array_prefix(row) + "[" + row + "],[" + row +
               ",42],{\"a\":" + row + ",\"b\":" + row + "}]";
  ASSERT_GT(input.size(), 65536u);
  Dom reference, actual;
  ASSERT_FALSE(hosq::detail::parse_value<json::SimpleReader>(reference, input));
  ASSERT_FALSE(
      hosq::detail::parse_value<NoJitReader>(actual, std::string_view(input)));
  std::string{}.swap(input);
  EXPECT_EQ(actual[181][0]["note"].as<DomKind::String>(), "東京\nend");
  EXPECT_EQ(actual[180][0]["note"].as<DomKind::String>(), "東京\nend");
  EXPECT_EQ(actual[181][1].as<DomKind::Int64>(), 42);
  EXPECT_EQ(actual[182]["b"]["children"][2][1].as<DomKind::Double>(), 2.5);
  EXPECT_EQ(actual, reference);
  actual[182]["a"]["note"] = "changed";
  EXPECT_EQ(actual[182]["b"]["note"].as<DomKind::String>(), "東京\nend");
}

TEST(JsonDomReuse, ComparesMiddleBytesAndChecksParentDelimiter) {
  const auto row = wide_object();
  const auto prefix = wide_array_prefix(row);
  auto changed = row;
  changed.replace(changed.find(":19,"), 4, ":91,");
  auto input = prefix + changed + "," + row + "]";
  Dom doc;
  ASSERT_FALSE(
      hosq::detail::parse_value<NoJitReader>(doc, std::string_view(input)));
  EXPECT_EQ(doc[180]["field19"].as<DomKind::Int64>(), 91);
  EXPECT_EQ(doc[181]["field19"].as<DomKind::Int64>(), 19);

  for (const auto* suffix : {"x]", ",]", " true]", "]false"}) {
    auto malformed = prefix + row + suffix;
    EXPECT_TRUE(hosq::detail::parse_value<NoJitReader>(
        doc, std::string_view(malformed)));
    EXPECT_EQ(doc[180]["field19"].as<DomKind::Int64>(), 91);
  }
}

TEST(JsonDomReuse, RejectsEquivalentKeysInOtherwiseMatchingObject) {
  const auto row = wide_object();
  auto duplicate = row;
  duplicate.replace(duplicate.find("field19"), 7, "field18");
  auto escaped = row;
  escaped.replace(escaped.find("field19"), 7, "field\\u0031\\u0038");
  for (const auto& last : {duplicate, escaped}) {
    auto input = wide_array_prefix(row) + last + "]";
    Dom doc;
    const auto error =
        hosq::detail::parse_value<StrictReader>(doc, std::string_view(input));
    EXPECT_EQ(error.code, ErrorCode::duplicate_member);
    EXPECT_TRUE(doc.empty());
  }
}

TEST(JsonDomReuse, ChangingSingleKeysKeepTheirSpellingAndScope) {
  using Checked = json::detail::DuplicateCheckingReader<json::SimpleReader>;
  for (const auto* row :
       {R"({"ix":1})", R"({"":2})", R"({"abcdefghijklm":3})", R"({"語":"字"})",
        R"({"\u0069d":4})", R"({"a":2,"b":3})", R"({"x":1,"\u0078":2})"}) {
    const std::string wire =
        std::string(R"([{"id":0},)") + row + R"(,{"id":5}])";
    Dom reference;
    const auto expected = hosq::detail::parse_value<Checked>(reference, wire);
    for (bool borrow : {false, true}) {
      auto input = wire;
      Dom doc;
      const auto err = borrow ? hosq::detail::parse_value<StrictReader>(
                                    doc, input.data(), input.size())
                              : hosq::detail::parse_value<StrictReader>(
                                    doc, std::string_view(input));
      ASSERT_EQ(err.code, expected.code);
      if (err) {
        EXPECT_EQ(err.offset, expected.offset);
        EXPECT_EQ(err.path, expected.path);
        EXPECT_EQ(err.detail, expected.detail);
      } else {
        doc.compact();
        input.clear();
        EXPECT_EQ(doc, reference);
      }
    }
  }
}

TEST(JsonDomReuse, OrderedScalarWidthAndFallback) {
  for (int width : {8, 9, 16, 17}) {
    std::string row = "{";
    for (int k = 1; k < width; ++k)
      row += "\"k" + std::to_string(k) + "\":" + std::to_string(k) + ",";
    auto prefix = "[" + row + R"("end":0},)" + row + R"("end":1},)" + row;
    for (const auto* last :
         {R"("end":2)", R"("alt":"語\n")", R"("a":[42])", R"("k\u0031":3)"}) {
      auto input = prefix + last + "}]";
      Dom doc, reference;
      auto expected = hosq::detail::parse_value<
          json::detail::DuplicateCheckingReader<json::SimpleReader>>(reference,
                                                                     input);
      auto err =
          hosq::detail::parse_value<StrictReader>(doc, std::string_view(input));
      ASSERT_EQ(err.code, expected.code);
      if (err) {
        EXPECT_EQ(err.offset, expected.offset);
        EXPECT_EQ(err.path, expected.path);
        EXPECT_EQ(err.detail, expected.detail);
      } else {
        EXPECT_EQ(doc, reference);
      }
    }
  }
}

}  // namespace
