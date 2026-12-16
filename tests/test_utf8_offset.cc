#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "hosq/detail/conversion/quoted_string.hh"
#include "hosq/detail/conversion/utf8.hh"

namespace {

TEST(Utf8Offset, UnicodeRangesAndFirstErrorsAcrossBlockBoundaries) {
  struct Example {
    std::string_view bytes;
    std::size_t first_error;
  };

  constexpr auto ok = std::string_view::npos;
  const auto examples = std::to_array<Example>({{.bytes = "\xc2\x80", .first_error = ok},
                                                {.bytes = "\xdf\xbf", .first_error = ok},
                                                {.bytes = "\xe0\xa0\x80", .first_error = ok},
                                                {.bytes = "\xed\x9f\xbf", .first_error = ok},
                                                {.bytes = "\xf0\x90\x80\x80", .first_error = ok},
                                                {.bytes = "\xf4\x8f\xbf\xbf", .first_error = ok},
                                                {.bytes = "\xc0\x80", .first_error = 0},
                                                {.bytes = "\xff", .first_error = 0},
                                                {.bytes = "\xe0\x9f\xbf", .first_error = 0},
                                                {.bytes = "\xed\xa0\x80", .first_error = 0},
                                                {.bytes = "\xf0\x8f\xbf\xbf", .first_error = 0},
                                                {.bytes = "\xf4\x90\x80\x80", .first_error = 0},
                                                {.bytes = "\xf5\x80\x80\x80", .first_error = 0},
                                                {.bytes = "\x80", .first_error = 0},
                                                {.bytes = "\xc2!", .first_error = 1},
                                                {.bytes = "\xe1\x80!", .first_error = 2},
                                                {.bytes = "\xf1\x80\x80!", .first_error = 3},
                                                {.bytes = "\xe0\x80!", .first_error = 2},
                                                {.bytes = "\xf4\xa0\x80!", .first_error = 3}});
  for (std::size_t offset = 48; offset < 112; ++offset) {
    for (const auto& e : examples)
      for (const auto suffix : {41, 97}) {
        const auto text = std::string(offset, 'a') + std::string(e.bytes) + std::string(suffix, 'b');
        EXPECT_EQ(hosq::detail::invalid_utf8_offset(text),
                  e.first_error == ok ? text.size() : offset + e.first_error);
      }
    for (const auto bytes :
         {"\xc2", "\xe1", "\xe1\x80", "\xf0", "\xf0\x90", "\xf0\x90\x80", "\xf0!"}) {
      const auto text = std::string(offset, 'a') + bytes;
      EXPECT_EQ(hosq::detail::invalid_utf8_offset(text), offset);
      const std::string prefix = "\xc2\xa2" + std::string(80, 'a');
      EXPECT_EQ(hosq::detail::invalid_utf8_offset(prefix + text), prefix.size() + offset);
    }
  }
}

TEST(Utf8Offset, LongMultibyteRunsPreserveFirstErrorsAndWidthChanges) {
  for (const auto unit :
       {"éa", "東", "🌏", "\xe0\xa0\x80", "\xed\x9f\xbf", "\xf0\x90\x80\x80", "\xf4\x8f\xbf\xbf"}) {
    std::string text;
    while (text.size() < 520) text += unit;
    text += "é/東京/🌏";
    EXPECT_EQ(hosq::detail::invalid_utf8_offset(text), text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
      const char saved = text[i];
      for (unsigned byte : {0u, 0x7fu, 0x80u, 0x90u, 0xa0u, 0xc0u, 0xc1u, 0xe0u, 0xedu, 0xf0u, 0xf4u,
                            0xf5u, 0xffu}) {
        text[i] = static_cast<char>(byte);
        EXPECT_EQ(hosq::detail::invalid_utf8_offset(text),
                  hosq::detail::invalid_utf8_impl<false>(text))
            << i << " / " << byte;
      }
      text[i] = saved;
    }
  }
}

TEST(Utf8Offset, LongAsciiPrefixPreservesTheFirstMalformedByte) {
  for (std::size_t offset : {63u, 64u, 65u, 95u, 96u, 97u, 255u, 256u, 257u, 4095u, 4096u, 4097u}) {
    std::string text(offset, 'a');
    EXPECT_EQ(hosq::detail::invalid_utf8_offset(text), offset);
    text += "\xf0\x90\x80\x80";
    EXPECT_EQ(hosq::detail::invalid_utf8_offset(text), text.size());
    text += "\xe1\x80!";
    EXPECT_EQ(hosq::detail::invalid_utf8_offset(text), offset + 6);
  }
}

TEST(Utf8Offset, BinaryOwnedStringsAtTheLongAsciiBoundary) {
  for (std::size_t size : {1023u, 1024u, 1025u, 4096u}) {
    std::string text(size, 'a');
    EXPECT_TRUE(hosq::detail::valid_binary_owned_utf8(text));
    text.replace(size - 4, 4, "\xf0\x90\x80\x80");
    EXPECT_TRUE(hosq::detail::valid_binary_owned_utf8(text));
    text[size - 1] = '!';
    EXPECT_FALSE(hosq::detail::valid_binary_owned_utf8(text));
    text.assign(size, 'a');
    text[64] = static_cast<char>(0xff);
    EXPECT_FALSE(hosq::detail::valid_binary_owned_utf8(text));
  }
}

TEST(Utf8Offset, BinaryMultibyteValidationPreservesErrorsAcrossLanes) {
  for (std::size_t offset : {13u, 14u, 15u, 16u, 29u, 30u, 31u, 32u, 62u, 63u, 64u, 65u}) {
    const auto prefix = std::string("\xc2\xa2") + std::string(offset - 2, 'a');
    for (std::string_view bytes :
         {"\xf0\x90\x80\x80", "\xf0\x8f\x80\x80", "\xed\xa0\x80", "\xe2!", "\x80"}) {
      const auto text = prefix + std::string(bytes) + std::string(96, 'b');
      EXPECT_EQ(hosq::detail::invalid_binary_utf8_offset(text),
                hosq::detail::invalid_utf8_offset(text));
    }
  }
  for (std::size_t length : {63u, 64u, 65u, 79u, 80u, 81u}) {
    auto cut = std::string("\xc2\xa2") + std::string(length - 4, 'x');
    cut += "\xf0\x90";
    EXPECT_EQ(hosq::detail::invalid_binary_utf8_offset(cut), length - 2);
  }
}

TEST(Utf8Offset, BinaryBlockTailChecksEveryAlignment) {
  constexpr std::string_view scalar = "\xf0\x90\x80\x80";
  for (std::size_t length = 64; length < 128; ++length) {
    for (std::size_t bytes = 1; bytes <= scalar.size(); ++bytes) {
      auto text = std::string("\xc2\xa2") + std::string(length - bytes - 2, 'a');
      text += scalar.substr(0, bytes);
      EXPECT_EQ(hosq::detail::invalid_binary_utf8_offset(text),
                bytes == scalar.size() ? length : length - bytes);
    }
    const auto seam = length - 32;
    for (std::size_t lead = seam - 3; lead < seam; ++lead) {
      auto text = std::string("\xc2\xa2") + std::string(length - 2, 'a');
      text.replace(lead, scalar.size(), scalar);
      EXPECT_EQ(hosq::detail::invalid_binary_utf8_offset(text), length);
      text[lead + 3] = '!';
      EXPECT_EQ(hosq::detail::invalid_binary_utf8_offset(text), lead + 3);
    }
  }
}

TEST(Utf8Offset, FreshBinaryStringCopiesOnlyValidInput) {
  using hosq::detail::read_new_binary_owned_string;
  for (std::size_t length : {1023u, 1024u, 1025u, 4095u, 4096u, 4097u, 8192u, 8193u}) {
    for (std::size_t at : std::array<std::size_t, 7>{14, 15, 30, 31, 62, 63, length - 4}) {
      std::string bytes(length, 'a');
      bytes.replace(at, 4, "\xf0\x90\x80\x80");
      std::string value;
      ASSERT_TRUE(read_new_binary_owned_string(value, bytes));
      ASSERT_EQ(value, bytes);

      bytes[at + 3] = '!';
      EXPECT_FALSE(read_new_binary_owned_string(value, bytes));
      bytes[at + 3] = static_cast<char>(0x80);
      EXPECT_EQ(value, bytes);
    }
    std::string truncated(length - 2, 'a');
    truncated += "\xf0\x90";
    std::string value;
    EXPECT_FALSE(read_new_binary_owned_string(value, truncated));
    EXPECT_TRUE(value.empty());
  }
}

TEST(Utf8Offset, LongQuotedPrefixStopsAtTheFirstSpecialByte) {
  using hosq::detail::string_codec::copy_record_prefix;
  for (std::size_t length : {255u, 256u, 257u, 511u, 512u, 513u}) {
    std::string input(length, 'a'), output(length, 'z');
    EXPECT_EQ(copy_record_prefix(output.data(), input), length);
    EXPECT_EQ(output, input);
    for (std::size_t offset :
         std::array<std::size_t, 10>{0, 15, 16, 31, 32, 47, 48, 63, 64, length - 1}) {
      for (char c : {'"', '\\', '\n', '\x7f', '\xc2'}) {
        input[offset] = c;
        EXPECT_EQ(copy_record_prefix(output.data(), input), offset);
        EXPECT_EQ(output.substr(0, offset), input.substr(0, offset));
        input[offset] = 'a';
      }
    }
  }
}

TEST(Utf8Offset, JsonLongTextResumesAtCharacterBoundaries) {
  using hosq::detail::string_codec::copy_record_escaped_tail;
  for (std::size_t at : {14u, 15u, 16u, 77u, 78u, 79u, 80u, 1021u, 1022u}) {
    auto prefix = std::string("é") + std::string(at - 2, 'a');
    for (std::string_view cp : {"é", "観", "💡"}) {
      auto input = prefix + std::string(cp) + '"';
      input.resize(1031, 'z');
      std::string out(6 * input.size(), 'x');
      auto* end = copy_record_escaped_tail(out.data(), input, out.size());
      ASSERT_NE(end, nullptr);
      auto expected = input;
      expected.insert(at + cp.size(), 1, '\\');
      EXPECT_EQ(std::string_view(out.data(), end - out.data()), expected);
      // A missing continuation before an ASCII byte must not be published.
      input[at + cp.size() - 1] = '!';
      EXPECT_EQ(copy_record_escaped_tail(out.data(), input, out.size()), nullptr);
    }
  }
}

#if defined(__aarch64__) && defined(__ARM_NEON)
#if defined(__AARCH64EL__)
TEST(Utf8Offset, PlainPrefixStopsAtFirstJsonByteInValidatedBlocks) {
  for (std::size_t pos = 16; pos < 144; ++pos) {
    // Mixed widths keep this on the general UTF-8 path.
    std::string text = "文é" + std::string(220, 'a');
    text[pos + 1] = '"';
    for (char stop : {'"', '\\', '\0', '\x1f', '\x7f'}) {
      text[pos] = stop;
      EXPECT_EQ(hosq::detail::plain_utf8_prefix<false>(text, nullptr), pos);
    }
    text[pos] = static_cast<char>(0xe2);
    EXPECT_LE(hosq::detail::plain_utf8_prefix<false>(text, nullptr), pos);
    text.replace(pos, 3, "\xed\xa0\x80");
    text[pos + 3] = '"';
    EXPECT_LE(hosq::detail::plain_utf8_prefix<false>(text, nullptr), pos);
  }
}
#endif

TEST(Utf8Offset, TwoByteScanStopsBeforeJsonDelimitersAndMalformedPairs) {
  for (std::size_t offset : {15u, 16u, 127u, 128u, 255u, 256u}) {
    const auto prefix = "é" + std::string(offset - 2, 'a');
    const auto suffix = std::string(300, 'b');
    for (const auto* stop : {"\"", "\\", "\x1f", "\x7f", "\xc0\x80", "\xc1\xbf", "\xc2!", "\x80"}) {
      const auto text = prefix + stop + suffix;
      EXPECT_LE(hosq::detail::plain_utf8_prefix<false>(text, nullptr), offset);
    }
    const auto valid = prefix + "é" + suffix;
    const auto n = hosq::detail::plain_utf8_prefix<false>(valid, nullptr);
    EXPECT_NE(n, offset + 1);
  }
}

TEST(Utf8Offset, CertifiedRangesCheckEveryByteAndResumeAtACharacter) {
  // Repeated character widths, not repeated bytes.
  std::string text;
  for (std::size_t j = 0; j < 1024; ++j)
    text += std::array<std::string_view, 3>{"観a", "字b", "表c"}[j % 3];
  std::string out(text.size(), '\0');
  auto view = std::string_view(text);
  ASSERT_TRUE(hosq::detail::copy_valid_long_binary_utf8(view, out.data()));
  EXPECT_EQ(out, text);

  constexpr std::size_t changed = 2048;
  text.replace(changed, 3, "\xed\xa0\x80");
  view = text;
  EXPECT_FALSE(hosq::detail::copy_valid_long_binary_utf8(view, out.data()));
  EXPECT_LT(hosq::detail::copy_utf8_interval_prefix(view, out.data()), changed + 1);

  text.replace(changed, 3, "観");
  text[changed + 3] = '"';
  view = text;
  const auto plain = hosq::detail::copy_utf8_interval_prefix<true>(view, out.data());
  EXPECT_LE(plain, changed + 3);
  EXPECT_EQ(std::string_view(out).substr(0, plain), view.substr(0, plain));

  std::string escaped(text.size() * 6, '\0');
  const auto* end =
      hosq::detail::string_codec::copy_record_escaped_tail(escaped.data(), view, escaped.size());
  ASSERT_NE(end, nullptr);
  text.insert(changed + 3, 1, '\\');
  EXPECT_EQ(std::string_view(escaped.data(), end - escaped.data()), text);
}

TEST(Utf8Offset, FusedPlainTextChecksAllAsciiBytesAtBlockBoundaries) {
  for (std::size_t offset : {0u, 15u, 16u, 31u, 32u, 255u, 256u, 268u}) {
    for (unsigned c = 0; c < 128; ++c) {
      std::string input(269, 'a'), output(input.size(), 'z');
      input[offset] = static_cast<char>(c);
      const bool plain = !hosq::detail::string_codec::needs_escape_or_validation<true>(c);
      const bool valid = hosq::detail::valid_utf8_blocks<true, true>(input, output.data());
      EXPECT_EQ(valid, plain);
      if (valid) EXPECT_EQ(output, input);
    }
  }
}
#endif

}  // namespace
