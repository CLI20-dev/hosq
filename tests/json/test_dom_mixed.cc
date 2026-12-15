#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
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

TEST(JsonDomMixedString, SimpleEscapeRunsAndWriterTails) {
  using namespace hosq;
  for (int i = 0; i < 32; ++i) {
    SCOPED_TRACE(i);
    for (int n : {0, 1, 2, 3, 4, 5, 8, 15, 16, 17, 32}) {
      SCOPED_TRACE(n);
      const std::string lead(i, 'x');
      const auto slashes = std::string(n, '\\');
      const auto tail =
          std::string(79 - i, 'a') + R"(\t)" + std::string(64 + i, 'z');
      const auto body =
          R"(\t\r\n)" + lead + slashes + slashes + R"(\"\b\f\t\r\n)" + tail;
      const auto expected = "\t\r\n" + lead + slashes + "\"\b\f\t\r\n" +
                            std::string(79 - i, 'a') + '\t' +
                            std::string(64 + i, 'z');
      const auto wire = "[\"" + body + "\"]";
      for (bool borrow : {true, false}) {
        Dom doc;
        auto input = wire;
        ASSERT_FALSE(borrow ? detail::parse_value<NoJitReader>(doc, input.data(),
                                                               input.size())
                            : detail::parse_value<NoJitReader>(
                                  doc, std::string_view(input)));
        EXPECT_EQ(doc[0].as<DomKind::String>(), expected);
        std::string output;
        ASSERT_FALSE(dump<json::Writer<>>(doc, output));
        EXPECT_EQ(output, wire);
      }
    }
    const auto start = R"(["\t\n\r)" + std::string(i + 16, 'a');
    for (const auto* bad : {"\\q", "\\uDFFF", "\x01", "\xf0\x90\x80"}) {
      const auto wire = start + bad + std::string(48, 'x') + "\"]";
      Dom doc;
      EXPECT_TRUE(detail::parse_value<NoJitReader>(doc, std::string_view(wire)));
    }
  }
}

TEST(JsonDomMixedString, AsciiUnicodeEscapeLength) {
  using namespace hosq;
  constexpr std::string_view hex = "0123456789abcdefABCDEF";
  for (const char high : std::string_view("078")) {
    for (int i = 0; i < 256; ++i) {
      const char low = static_cast<char>(i);
      const auto pos = hex.find(low);
      const auto input = std::string(R"(["\t\r\n\u00)") + high + low +
                         std::string(64, 'x') + "\"]";
      Dom doc;
      const auto err =
          detail::parse_value<NoJitReader>(doc, std::string_view(input));
      if (pos == std::string_view::npos) {
        EXPECT_TRUE(err);
        continue;
      }
      ASSERT_FALSE(err);
      const auto digit = static_cast<int>(pos >= 16 ? pos - 6 : pos);
      const auto code = (high - '0') * 16 + digit;
      std::string expected = "\t\r\n";
      if (code >= 128) expected += static_cast<char>(0xc2);
      expected += static_cast<char>(code);
      expected.append(64, 'x');
      EXPECT_EQ(doc[0].as<DomKind::String>(), expected);
    }
  }
}

}  // namespace
