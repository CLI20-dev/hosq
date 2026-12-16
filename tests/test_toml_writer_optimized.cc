#include <gtest/gtest.h>

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace hosq {
namespace {

template <class W>
void begin_value(W& writer) {
  writer.write({.length = 0, .type = TokenType::ObjectBegin, .context = 0});
  ASSERT_TRUE(writer.template write_const_key<"value">());
}

auto legacy_float(double value) -> std::string {
  std::array<char, 128> buf{};
  const auto converted = std::to_chars(buf.data(), buf.data() + buf.size(), value);
  EXPECT_EQ(converted.ec, std::errc{});
  std::string output(buf.data(), converted.ptr);
  if (std::isfinite(value) && output.find_first_of(".eE") == std::string::npos) output += ".0";
  return output;
}

// TEST defines its own signature.
// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, FloatSpellingMatchesShortestToChars) {
  constexpr std::array nums{-0.0,
                            0.0,
                            0.0625,
                            0.0625 - 0x1p-57,
                            -0.0625 - 0x1p-56,
                            65.0 / 1024,
                            -9999.9990234375,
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
                                       std::string(1, static_cast<char>(0xff))};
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

// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, StandardEscapesPreserveSpellingAndOutputLimits) {
  std::string controls;
  for (unsigned c = 0; c < 32; ++c) controls.push_back(static_cast<char>(c));
  controls.push_back(static_cast<char>(127));
  for (const auto n : {0u, 31u, 32u, 63u, 64u, 511u, 512u, 513u, 1024u}) {
    for (const auto offset : {0u, n / 2, n}) {
      const auto value =
          std::string(offset, 'a') + controls + "α 観測" + std::string(n - offset, 'x');
      std::string output;
      toml::Writer writer(output);
      begin_value(writer);
      ASSERT_TRUE(writer.write_string(value));
      EXPECT_EQ(output, std::string("\"value\" = ") + detail::quoted_string(value) + "\n");
    }
  }
  std::string bounded;
  toml::Writer<64, 64> limited(bounded);
  begin_value(limited);
  EXPECT_FALSE(limited.write_string(std::string(11, char(1))));
  EXPECT_EQ(limited.error().code, ErrorCode::output_too_large);
  EXPECT_EQ(limited.error().offset, 10u);
  EXPECT_EQ(bounded, "\"value\" = ");

  std::string invalid;
  toml::Writer writer(invalid);
  begin_value(writer);
  EXPECT_FALSE(writer.write_string(std::string(40, char(127)) + char(255)));
  EXPECT_EQ(writer.error().code, ErrorCode::invalid_utf8);
  EXPECT_EQ(invalid, "\"value\" = ");
}

// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, RecordArraySnapshotsAliasedOutputBeforeWriting) {
  struct Row {
    hosq::Field<"name", cursor_test::Text> name;
    hosq::Field<"id", types::Int64> id;
  };

  using Element = Elem<scan::object | decode::to<Row> | store::assign, encode::value>;
  using Pipeline = typename cursor_test::List<Element>::encoder_type;
  for (const auto size : {std::size_t{5}, std::size_t{4096}}) {
    std::vector<Row> rows(2);
    *rows[0].id = 1;
    *rows[1].name = std::string(size, 'x');
    *rows[1].id = 2;
    auto& output = *rows[1].name;
    auto expected_rows = rows;
    auto expected = output;
    toml::Writer writer(output), oracle(expected);
    begin_value(writer);
    begin_value(oracle);
    // Snapshot at entry to the array encoder (the key was already emitted).
    *expected_rows[1].name = expected;
    ext::EncodePipeline<decltype(writer), Pipeline>::encode(rows, writer);
    ASSERT_TRUE(detail::encode_native_value(expected_rows, oracle));
    EXPECT_FALSE(writer.error());
    EXPECT_EQ(output, expected);
  }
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
    hosq::Field<"large", cursor_test::List<types::Int64>> value;
  } data;

  const std::vector<std::int64_t> values{0,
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
    ASSERT_FALSE(hosq::dump<toml::Writer<>>(data, out));
    EXPECT_EQ(out, expected);
  }
}

struct TomlRecord {
  hosq::Field<"name", cursor_test::Text> name;
  hosq::Field<"items", cursor_test::List<types::Int64>> items;
};

template <class Row>
using RecordRows =
    Elem<scan::array | decode::detail::collect<scan::object | decode::to<Row>> | store::assign,
         encode::value>;

// Compare both successful bytes and the exact partial output/error left by
// the native per-row encoder. The outer array starts inside a root table.
template <size_t Depth>
void check_record_rows(RecordRows<TomlRecord>& rows) {
  std::string fast, native;
  toml::Writer<Depth> w(fast), oracle(native);
  begin_value(w);
  begin_value(oracle);
  using Pipe = typename RecordRows<TomlRecord>::encoder_type;
  EncodeContext<typename RecordRows<TomlRecord>::storage_type, decltype(w)> ctx{rows.value(), w};
  detail::invoke_stored_encoder<Pipe>(rows.value(), ctx);
  (void)detail::encode_native_value(rows.value(), oracle);
  EXPECT_EQ(w.error().code, oracle.error().code);
  EXPECT_EQ(w.error().offset, oracle.error().offset);
  EXPECT_EQ(w.error().path, oracle.error().path);
  EXPECT_EQ(fast, native);
}

// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, RecordBatchRetainsEscapesBoundsDepthAndErrorPath) {
  RecordRows<TomlRecord> rows;
  for (const auto length : {0U, 12U, 1400U, 7U}) {
    auto& r = rows.value().emplace_back();
    *r.name = length == 12 ? "non-ASCII α \"quoted\"" : "plain";
    *r.items = std::vector<std::int64_t>(length, std::numeric_limits<std::int64_t>::min());
  }
  check_record_rows<64>(rows);
  check_record_rows<3>(rows);
  *rows.value().back().name = std::string(1, static_cast<char>(0xff));
  check_record_rows<64>(rows);
}

// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, TypedRecordArraysAlsoUseExactElementSemantics) {
  using E = Elem<scan::object | decode::to<TomlRecord> | store::assign, encode::value>;

  struct Doc {
    hosq::Field<"rows", cursor_test::List<E>> rows;
  };

  Doc doc;
  auto& row = (*doc.rows).emplace_back();
  *row.name = "plain";
  *row.items = std::vector<std::int64_t>{-1, 2};
  std::string output;
  ASSERT_FALSE(hosq::dump<toml::Writer<>>(doc, output));
  EXPECT_EQ(output, R"("rows" = [{"name" = "plain", "items" = [-1, 2]}])"
                    "\n");
}

// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, RealRecordArraysRetainNativeSpellingAndErrors) {
  struct Row {
    hosq::Field<"name", cursor_test::Text> name;
    hosq::Field<"ratio", types::Float64> ratio;
    hosq::Field<"points", cursor_test::List<types::Float64>> points;
  };

  std::vector<Row> rows;
  for (std::size_t length : {0U, 2U, 3U, 1300U}) {
    auto& row = rows.emplace_back();
    *row.name = length == 3 ? "escape \" α" : "ascii";
    *row.ratio = length == 3 ? -1.0e-291 : -0.0;
    *row.points = std::vector<double>(length, 1.0 / 17.0);
    if (length > 1) {
      row.points->front() = std::numeric_limits<double>::infinity();
      row.points->back() = length == 2 ? -0.0 : std::numeric_limits<double>::quiet_NaN();
    }
  }
  using E = Elem<scan::object | decode::to<Row> | store::assign, encode::value>;
  using P = typename cursor_test::List<E>::encoder_type;
  for (const std::size_t capacity : {0U, 8192U, 256000U}) {
    std::string native, fast;
    fast.reserve(capacity);
    toml::Writer<64> writer(fast), oracle(native);
    begin_value(writer);
    begin_value(oracle);
    ext::EncodePipeline<decltype(writer), P>::encode(rows, writer);
    (void)detail::encode_native_value(rows, oracle);
    EXPECT_EQ(writer.error().code, oracle.error().code);
    EXPECT_EQ(writer.error().offset, oracle.error().offset);
    EXPECT_EQ(writer.error().path, oracle.error().path);
    EXPECT_EQ(fast, native);
  }
  *rows.back().name = std::string(1, static_cast<char>(0xff));
  std::string native, fast;
  toml::Writer<64> writer(fast), oracle(native);
  begin_value(writer);
  begin_value(oracle);
  ext::EncodePipeline<decltype(writer), P>::encode(rows, writer);
  (void)detail::encode_native_value(rows, oracle);
  EXPECT_EQ(writer.error().code, oracle.error().code);
  EXPECT_EQ(writer.error().offset, oracle.error().offset);
  EXPECT_EQ(writer.error().path, oracle.error().path);
  EXPECT_EQ(fast, native);
}

// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, RecordStringsMatchNativeUtf8EscapingAndErrors) {
  std::vector<std::string> cases{"",
                                 "printable ASCII",
                                 "α 観測 🛰️",
                                 std::string(1800, '\\'),
                                 "quote: \"",
                                 "\xc2",
                                 "\x80",
                                 "\xc0\x80",
                                 "\xed\xa0\x80",
                                 "\xf4\x90\x80\x80",
                                 "\xe0\x80\x80",
                                 "\xf0\x80\x80\x80",
                                 "\xf5\x80\x80\x80",
                                 "\xe2x\xa1",
                                 "\xf0\x90x\x80"};
  std::string controls;
  for (unsigned byte = 0; byte < 32; ++byte) controls.push_back(static_cast<char>(byte));
  controls.push_back('\x7f');
  cases.push_back(controls);
  cases.push_back(std::string(200, 'a') + '\\' + controls + "星");
  for (std::size_t i = 0; i < 33; ++i)
    cases.push_back(std::string(i, 'x') + "α\\\"🛰️" + std::string(34 - i, 'y'));
  for (const auto& input : cases) {
    RecordRows<TomlRecord> rows;
    for (const auto& value : {std::string("prefix"), input, std::string("tail")}) {
      auto& row = rows.value().emplace_back();
      *row.name = value;
      *row.items = std::vector<std::int64_t>{1, -12345};
    }
    check_record_rows<64>(rows);
  }
}

struct CountExplicitFieldWrites {
  static inline int calls = 0;

  auto operator()(std::int32_t value) const -> std::int32_t {
    ++calls;
    return value + 1;
  }
};

// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, RecordsDoNotBypassCustomElementPipeline) {
  using Custom = Elem<scan::scalar | decode::detail::number<std::int32_t> | store::assign,
                      step<CountExplicitFieldWrites> | encode::value>;

  struct Row {
    hosq::Field<"items", cursor_test::List<Custom>> items;
  };

  struct Doc {
    Entry<Key<"rows">, RecordRows<Row>> rows;
  };

  Doc doc;
  *doc.rows->emplace_back().items = std::vector<std::int32_t>{1, 4};
  std::string out;

  CountExplicitFieldWrites::calls = 0;
  ASSERT_FALSE(hosq::dump<toml::Writer<>>(doc, out));
  EXPECT_EQ(CountExplicitFieldWrites::calls, 2);
  EXPECT_EQ(out, "\"rows\" = [{\"items\" = [2, 5]}]\n");
}

#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
// NOLINTNEXTLINE(modernize-use-trailing-return-type)
TEST(TomlWriterOptimized, RecordSourceCanOwnTheDestinationString) {
  RecordRows<TomlRecord> rows;
  auto& r = rows.value().emplace_back();
  *r.name = "start";
  *r.items = std::vector<std::int64_t>{-1, 2};
  auto& output = *r.name;
  toml::Writer writer(output);
  begin_value(writer);
  const auto prefix = output;
  ext::EncodePipeline<decltype(writer), typename decltype(rows)::encoder_type>::encode(rows.value(),
                                                                                       writer);
  EXPECT_FALSE(writer.error());
  EXPECT_EQ(output,
            prefix + "[{\"name\" = " + detail::quoted_string(prefix) + ", \"items\" = [-1, 2]}]\n");
}
#endif

}  // namespace
}  // namespace hosq
