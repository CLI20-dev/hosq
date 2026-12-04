#include <gtest/gtest.h>

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/hosq.hh"
#include "hosq/toml/writer.hh"

namespace hosq {
namespace {

template <class W>
void begin_value(W& writer) {
  writer.write({.length = 0, .type = TokenType::ObjectBegin, .context = 0});
  ASSERT_TRUE(writer.template write_const_key<"value">());
}

auto legacy_float(double value) -> std::string {
  std::array<char, 128> buf{};
  const auto converted =
      std::to_chars(buf.data(), buf.data() + buf.size(), value);
  EXPECT_EQ(converted.ec, std::errc{});
  std::string output(buf.data(), converted.ptr);
  if (std::isfinite(value) && output.find_first_of(".eE") == std::string::npos)
    output += ".0";
  return output;
}

// TEST defines its own signature.
// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, FloatSpellingMatchesShortestToChars) {
  constexpr std::array nums{-0.0,
                            0.0,
                            0.125,
                            -0.125,
                            -0.375,
                            0.75,
                            1.0,
                            15.5,
                            -0.3,
                            9'999.875,
                            -9'999.875,
                            10'000.0,
                            100'000.0,
                            0x1p-1022,
                            0x1p-1074,
                            1.0e60,
                            1.0e-60,
                            std::numeric_limits<double>::max(),
                            std::numeric_limits<double>::infinity(),
                            -std::numeric_limits<double>::infinity(),
                            std::numeric_limits<double>::quiet_NaN()};
  for (const auto number : nums) {
    std::string out;
    toml::Writer writer(out);
    begin_value(writer);
    ASSERT_TRUE(writer.write_number(number));
    EXPECT_EQ(out, "\"value\" = " + legacy_float(number) + "\n");
  }
}

// TEST defines its own signature.
// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, ShortStringsKeepEscapesLimitsAndAliasing) {
  const std::vector<std::string> cases{"",
                                       std::string(17, 'x'),
                                       std::string(64, 'm'),
                                       std::string(65, 'n'),
                                       "\" \\ \r\t",
                                       "astronomy α 残差",
                                       std::string(1, char(0xff))};
  for (const auto& value : cases) {
    std::string output, bounded;
    output.reserve(512);
    toml::Writer writer(output);
    toml::Writer<64, 512> baseline(bounded);
    begin_value(writer);
    begin_value(baseline);
    EXPECT_EQ(writer.write_string(value), baseline.write_string(value));
    EXPECT_EQ(writer.error().code, baseline.error().code);
    EXPECT_EQ(writer.error().offset, baseline.error().offset);
    EXPECT_EQ(writer.error().detail, baseline.error().detail);
    EXPECT_EQ(output, bounded);
  }
  std::string alias;
  toml::Writer writer(alias);
  begin_value(writer);
  writer.write({.length = 0, .type = TokenType::ArrayBegin, .context = 0});
  ASSERT_TRUE(writer.write_string("before"));
  // Points into the *writer's output*, including the leading quote, so use a
  // short quote-free portion to exercise the fast string alias guard.
  ASSERT_TRUE(writer.write_string(std::string_view{alias}.substr(1, 5)));
  writer.write({.length = 0, .type = TokenType::ArrayEnd, .context = 0});
  EXPECT_EQ(alias, "\"value\" = [\"before\", \"value\"]\n");
}

// TEST defines its own signature.
// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, PackedConstantKeysKeepExactDuplicateChecks) {
  std::string out;
  toml::Writer writer(out);
  writer.write({.length = 0, .type = TokenType::ObjectBegin, .context = 0});
  ASSERT_TRUE(writer.write_const_key<"short">());
  ASSERT_TRUE(writer.write_boolean(true));
  ASSERT_TRUE(writer.write_const_key<"shorter">());
  ASSERT_TRUE(writer.write_boolean(true));
  ASSERT_TRUE(writer.write_const_key<"long-shared-prefix-key">());
  ASSERT_TRUE(writer.write_boolean(false));
  ASSERT_TRUE(writer.write_const_key<"long-shared-prefix-keys">());
  ASSERT_TRUE(writer.write_boolean(false));
  const auto prefix = out;
  EXPECT_FALSE(writer.write_const_key<"short">());
  EXPECT_EQ(writer.error().code, ErrorCode::duplicate_member);
  EXPECT_EQ(writer.error().offset, prefix.size());
  EXPECT_EQ(out, prefix);
}

// TEST defines its own signature.
// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, WideIntsKeepEquivalentOutputAtEveryCapacity) {
  struct Data {
    types::Array<"large", types::value::Int64> value;
  } data;
  const std::vector<std::int64_t> values{
      0,
      -1,
      99,
      99'999'999,
      100'000'000,
      -100'000'001,
      9'999'999'999'999'999,
      10'000'000'000'000'000,
      std::numeric_limits<std::int64_t>::min(),
      std::numeric_limits<std::int64_t>::max()};
  *data.value = values;
  std::string expected = "\"large\" = [";
  for (const auto n : values) {
    if (expected.back() != '[') expected += ", ";
    expected += std::to_string(n);
  }
  expected += "]\n";
  for (const auto capacity : {0U, 64U, 128U, 256U, 1024U}) {
    std::string out;
    out.reserve(capacity);
    toml::Writer writer(out);
    ASSERT_TRUE(encode_into(data, writer));
    EXPECT_EQ(out, expected);
  }
}

}  // namespace
}  // namespace hosq
