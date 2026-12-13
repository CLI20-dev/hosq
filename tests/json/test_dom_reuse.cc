#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;

std::string wide_object() {
  std::string row = "{";
  for (int i = 0; i < 32; ++i)
    row += "\"field" + std::to_string(i) + "\":" + std::to_string(i) + ",";
  row += R"("n\u006fte":"東京\nend","children":[{},[],[1,2.5,null,false]],)";
  row += R"("id":18446744073709551615,"min":-9223372036854775808})";
  return row;
}

// Many wide objects select the indexed copy loop on supported machines.
std::string wide_array_prefix(const std::string& row) {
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
  Dom<> reference, actual;
  ASSERT_FALSE(parse<json::SimpleReader>(reference, input));
  ASSERT_FALSE(parse<json::Reader<>>(actual, std::string_view(input)));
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
  Dom<JIT_DISABLE> doc;
  ASSERT_FALSE(parse<json::Reader<>>(doc, std::string_view(input)));
  EXPECT_EQ(doc[180]["field19"].as<DomKind::Int64>(), 91);
  EXPECT_EQ(doc[181]["field19"].as<DomKind::Int64>(), 19);

  for (const auto* suffix : {"x]", ",]", " true]", "]false"}) {
    auto malformed = prefix + row + suffix;
    EXPECT_TRUE(parse<json::Reader<>>(doc, std::string_view(malformed)));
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
    Dom<> doc;
    const auto error = parse<json::Reader<>>(doc, std::string_view(input));
    EXPECT_EQ(error.code, ErrorCode::duplicate_member);
    EXPECT_TRUE(doc.empty());
  }
}

}  // namespace
