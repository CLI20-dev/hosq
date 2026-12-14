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

TEST(JsonDomMixedString, EscapeAndUtf8AcrossBlocks) {
  using namespace hosq;
  for (int i = 0; i < 32; ++i) {
    SCOPED_TRACE(i);
    const std::string prefix = "語" + std::string(13 + i, 'a');
    const auto tail = std::string(39, 'x') + "🎶";
    for (bool borrow : {false, true}) {
      auto check = [&](std::string wire, std::string expected) -> void {
        auto input = R"(["\r\n)" + prefix + wire + tail + "\"]";
        Dom doc;
        const auto err = borrow ? hosq::detail::parse_value<NoJitReader>(
                                      doc, input.data(), input.size())
                                : hosq::detail::parse_value<NoJitReader>(
                                      doc, std::string_view(input));
        ASSERT_FALSE(err);
        if (!borrow) input.assign(input.size(), '#');
        EXPECT_EQ(doc[0].as<DomKind::String>(),
                  "\r\n" + prefix + expected + tail);
      };
      check("é日🎶", "é日🎶");
      check(R"(\t\b\f\r\n\/\")", "\t\b\f\r\n/\"");
      check(R"(\\\uD83C\uDFB6)", "\\🎶");
      check(R"(\u0000)", std::string(1, '\0'));
    }
    for (const auto* bad : {"\\q", "\\uD800", "\x01", "\xc0\x80", "\xed\xa0\x80",
                            "\xf4\x90\x80\x80", "\xe3\x80"}) {
      const auto input = R"(["\r\n)" + prefix + bad + tail + "\"]";
      Dom doc;
      EXPECT_TRUE(
          hosq::detail::parse_value<NoJitReader>(doc, std::string_view(input)));
    }
    const auto key = "\\r\\n" + prefix;
    const auto obj = "{\"" + key + "\\t" + tail + "\":0,\"" + key + "\\u0009" +
                     tail + "\":1}";
    Dom doc;
    const auto err =
        hosq::detail::parse_value<StrictReader>(doc, std::string_view(obj));
    EXPECT_EQ(err.code, ErrorCode::duplicate_member);
  }
}

}  // namespace
