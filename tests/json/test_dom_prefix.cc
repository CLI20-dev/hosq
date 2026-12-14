#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {

using StrictReader =
    hosq::json::Reader<hosq::json::enable<hosq::json::check_duplication> |
                       hosq::json::disable<hosq::json::jit>>;
using NoJitReader = hosq::json::Reader<hosq::json::disable<hosq::json::jit>>;

TEST(JsonDomString, AdjacentEscapesAndUtf8AtBlockEnds) {
  using namespace hosq;
  for (int n : {0, 7, 8, 15, 16, 31, 32, 63, 64, 127, 128, 513}) {
    const std::string prefix(n, 'x');
    const auto raw = prefix + R"(\n\r\t\"\\文\uD83D\uDE00é\n)";
    const auto decoded = prefix + "\n\r\t\"\\文😀é\n";
    for (bool borrow : {false, true}) {
      Dom doc;
      auto read = [&](std::string& input) -> Error {
        return borrow ? hosq::detail::parse_value<StrictReader>(
                            doc, input.data(), input.size())
                      : hosq::detail::parse_value<StrictReader>(
                            doc, std::string_view(input));
      };
      auto input = R"({"s":")" + raw + "\"}";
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

TEST(JsonDomLiteral, CompleteSpellingInRecordsAndAtEndOfInput) {
  using namespace hosq;
  const auto prefix = std::string(R"([{"v":true},{"v":)");
  const auto padding = R"(},")" + std::string(520, 'x') + R"(",)";
  for (bool borrow : {false, true}) {
    const auto read = [borrow](auto& doc, std::string& input) -> auto {
      return borrow ? hosq::detail::parse_value<NoJitReader>(doc, input.data(),
                                                             input.size())
                    : hosq::detail::parse_value<NoJitReader>(
                          doc, std::string_view(input));
    };
    auto input = prefix + "false" + padding + "null]";
    Dom doc;
    ASSERT_FALSE(read(doc, input));
    EXPECT_EQ(doc[0]["v"].as<DomKind::Bool>(), true);
    EXPECT_EQ(doc[1]["v"].as<DomKind::Bool>(), false);
    EXPECT_TRUE(doc[3].is<DomKind::Null>());
    for (const char* bad :
         {"tru", "trux", "true0", "fals", "falsE", "nul", "nullx"}) {
      auto row = prefix + bad + padding + "null]";
      auto last = prefix + "false" + padding + bad + "]";
      EXPECT_TRUE(read(doc, row)) << bad;
      EXPECT_TRUE(read(doc, last)) << bad;
    }
  }
}

}  // namespace
