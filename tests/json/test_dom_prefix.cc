#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {

TEST(JsonDomString, AdjacentEscapesAndUtf8AtBlockEnds) {
  using namespace hosq;
  for (int n : {0, 7, 8, 15, 16, 31, 32, 63, 64, 127, 128, 513}) {
    const std::string prefix(n, 'x');
    const auto raw = prefix + R"(\n\r\t\"\\文\uD83D\uDE00é\n)";
    const auto decoded = prefix + "\n\r\t\"\\文😀é\n";
    for (bool borrow : {false, true}) {
      Dom<JIT_DISABLE> doc;
      auto read = [&](std::string& input) {
        return borrow ? parse<json::Reader<>>(doc, input.data(), input.size())
                      : parse<json::Reader<>>(doc, std::string_view(input));
      };
      auto input = "{\"s\":\"" + raw + "\"}";
      ASSERT_FALSE(read(input)) << n;
      if (!borrow) input.assign(input.size(), '#');
      for (int i = 0; i != 2; ++i)
        EXPECT_EQ(doc["s"].as<DomKind::String>(), decoded) << n;
      auto dup = "{\"" + raw + "\":0,\"" + raw.substr(0, raw.size() - 2) +
                 "\\u000a\":1}";
      EXPECT_EQ(read(dup).code, ErrorCode::duplicate_member) << n;
      for (const char* bad :
           {"\\q", "\\uD800", "\x01", "\x80", "\xe0\x80", "\xf4\x90\x80\x80"}) {
        auto invalid = "[\"" + raw + bad + "\"]";
        EXPECT_TRUE(read(invalid)) << n;
      }
    }
  }
}

}  // namespace
