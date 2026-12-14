#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;

auto little_endian(std::uint64_t value, std::size_t width = 4) -> std::string {
  std::string out;
  for (std::size_t i = 0; i < width; ++i)
    out.push_back(static_cast<char>(value >> (8 * i)));
  return out;
}

auto bson_element(char marker, std::string_view key, std::string_view payload)
    -> std::string {
  std::string out(1, marker);
  out += key;
  out += '\0';
  out += payload;
  return out;
}

auto bson_document(std::string_view elements) -> std::string {
  auto out = little_endian(elements.size() + 5);
  out += elements;
  out += '\0';
  return out;
}

struct TypedArrays {
  hosq::Field<"readings", cursor_test::List<types::Int32>> readings;
  hosq::Field<"id", types::Int32> id;
};

struct WritableArrays {
  hosq::Field<"readings", cursor_test::List<types::Int32>> readings;
  hosq::Field<"id", types::Int32> id;
};

auto int32_array(const std::vector<std::int32_t>& values) -> std::string {
  std::string elements;
  for (std::size_t i = 0; i < values.size(); ++i)
    elements +=
        bson_element('\x10', std::to_string(i),
                     little_endian(static_cast<std::uint32_t>(values[i])));
  return bson_document(elements);
}

TEST(BsonTypedArrays, WireAndLengthBoundaries) {
  for (const auto size :
       {0U, 1U, 9U, 10U, 11U, 99U, 100U, 101U, 210U, 499U, 999U, 1000U, 1001U,
        1099U, 1100U, 2048U, 9999U, 10000U, 10001U}) {
    SCOPED_TRACE(size);
    std::vector<std::int32_t> values(size);
    for (std::size_t i = 0; i < size; ++i)
      values[i] = i % 2 == 0 ? std::numeric_limits<std::int32_t>::min()
                             : std::numeric_limits<std::int32_t>::max();
    const auto arr = bson_element('\x04', "readings", int32_array(values));
    const auto id = bson_element('\x10', "id", little_endian(23));
    WritableArrays src;
    *src.readings = values;
    *src.id = 23;
    std::string out;
    bson::Writer writer(out);
    ASSERT_FALSE(dump(src, writer));
    EXPECT_EQ(out, bson_document(arr + id));

    TypedArrays decoded;
    // Opposite field order, not an ordered-layout shortcut.
    ASSERT_TRUE(hosq::detail::parse_value<bson::Reader<>>(
                    decoded, bson_document(id + arr))
                    .is_ok());

    EXPECT_EQ((*decoded.readings), values);
    EXPECT_EQ(*decoded.id, 23);
  }
}

TEST(BsonTypedArrays, PreservesFallbackForMixedWidthsAndMalformedKeys) {
  std::string mixed = bson_element('\x12', "0", little_endian(4, 8));
  for (std::size_t i = 1; i < 17; ++i)
    mixed += bson_element('\x10', std::to_string(i), little_endian(i));
  const auto into_doc = [](std::string_view body) -> std::string {
    return bson_document(bson_element('\x04', "readings", bson_document(body)) +
                         bson_element('\x10', "id", little_endian(23)));
  };
  TypedArrays decoded;
  ASSERT_TRUE(hosq::detail::parse_value<bson::Reader<>>(decoded, into_doc(mixed))
                  .is_ok());

  ASSERT_EQ(decoded.readings->size(), 17U);
  EXPECT_EQ((*decoded.readings)[0], 4);
  EXPECT_EQ((*decoded.readings)[16], 16);

  for (const auto marker : {'\x10', '\x12'}) {
    SCOPED_TRACE(static_cast<int>(marker));
    TypedArrays bad_key;
    const auto wrong =
        bson_element(marker, "1", little_endian(4, marker == '\x10' ? 4 : 8));
    EXPECT_EQ(
        hosq::detail::parse_value<bson::Reader<>>(bad_key, into_doc(wrong)).code,
        ErrorCode::invalid_token);
    TypedArrays invalid_utf8;
    const auto bad_utf8 =
        bson_element(marker, "\xff", little_endian(4, marker == '\x10' ? 4 : 8));
    EXPECT_EQ(hosq::detail::parse_value<bson::Reader<>>(invalid_utf8,
                                                        into_doc(bad_utf8))
                  .code,
              ErrorCode::invalid_utf8);
  }
}

TEST(BsonTypedArrays, PreservesBoundedPartialWritesAndStagingCrossings) {
  struct Value {
    hosq::Field<"a", cursor_test::List<types::Int32>> a;
  };

  Value short_input;
  *short_input.a = std::vector<std::int32_t>{1, 2};
  std::string out;
  bson::Writer<64, 23> bounded(out);
  EXPECT_TRUE(dump(short_input, bounded));
  EXPECT_EQ(bounded.error().code, ErrorCode::output_too_large);
  EXPECT_EQ(out,
            std::string(4, '\0') +
                bson_element('\x04', "a",
                             std::string(4, '\0') +
                                 bson_element('\x10', "0", little_endian(1))));

  struct Values {
    hosq::Field<"s", cursor_test::Text> s;
    hosq::Field<"a", cursor_test::List<types::Int32>> a;
  };

  Values data;
  *data.s = std::string(4000, 'x');
  *data.a = std::vector<std::int32_t>(100, -1);
  std::string crossing;
  bson::Writer writer(crossing);
  ASSERT_FALSE(dump(data, writer));
  EXPECT_EQ(crossing,
            bson_document(bson_element('\x02', "s",
                                       little_endian(4001) + (*data.s) + '\0') +
                          bson_element('\x04', "a", int32_array((*data.a)))));
}

auto int64_array(const std::vector<std::int64_t>& values) -> std::string {
  std::string elements;
  for (std::size_t i = 0; i < values.size(); ++i)
    elements +=
        bson_element('\x12', std::to_string(i),
                     little_endian(static_cast<std::uint64_t>(values[i]), 8));
  return bson_document(elements);
}

TEST(BsonTypedArrays, Int64WriterKeepsWireWidthAndBoundaries) {
  struct Record {
    hosq::Field<"s", cursor_test::Text> s;
    hosq::Field<"a", cursor_test::List<types::Int64>> a;
  };

  constexpr std::array<std::int64_t, 5> extrema{
      std::numeric_limits<std::int64_t>::min(),
      std::numeric_limits<std::int64_t>::max(),
      -1,
      0,
      23,
  };
  for (const auto padding : {0U, 4000U}) {
    for (const auto size :
         {0U, 1U, 9U, 10U, 11U, 99U, 100U, 101U, 210U, 499U, 999U, 1000U, 1001U,
          1099U, 1100U, 2048U, 9999U, 10000U, 10001U}) {
      SCOPED_TRACE(padding);
      SCOPED_TRACE(size);
      Record data;
      *data.s = std::string(padding, 'x');
      std::vector<std::int64_t> values(size);
      for (std::size_t i = 0; i < size; ++i) values[i] = extrema[i % 5];
      *data.a = values;
      std::string out;
      bson::Writer writer(out);
      ASSERT_FALSE(dump(data, writer));
      EXPECT_EQ(out,
                bson_document(
                    bson_element('\x02', "s",
                                 little_endian(padding + 1) + (*data.s) + '\0') +
                    bson_element('\x04', "a", int64_array(values))));
      Record decoded;
      ASSERT_TRUE(
          hosq::detail::parse_value<bson::Reader<>>(decoded, out).is_ok());
      EXPECT_EQ(*decoded.a, values);
    }
  }
}

TEST(BsonTypedArrays, Int64WriterKeepsPartialOutputAtLimit) {
  struct Record {
    hosq::Field<"a", cursor_test::List<types::Int64>> a;
  };

  Record data;
  *data.a = std::vector<std::int64_t>{1, 2};
  std::string out;
  bson::Writer<64, 25> bounded(out);
  EXPECT_TRUE(dump(data, bounded));
  EXPECT_EQ(bounded.error().code, ErrorCode::output_too_large);
  EXPECT_EQ(
      out, std::string(4, '\0') +
               bson_element('\x04', "a",
                            std::string(4, '\0') +
                                bson_element('\x12', "0", little_endian(1, 8))));
}

TEST(BsonTypedArrays, Int64ReaderChecksMixedWidthsAndCanonicalIndices) {
  struct Record {
    hosq::Field<"readings", cursor_test::List<types::Int64>> readings;
  };

  const auto into_doc = [](std::string_view body) -> auto {
    return bson_document(bson_element('\x04', "readings", bson_document(body)));
  };
  for (const auto size : {0U, 1U, 9U, 10U, 11U, 46U, 48U, 49U, 100U}) {
    SCOPED_TRACE(size);
    std::vector<std::int64_t> expected;
    std::string wire;
    for (std::size_t i = 0; i < size; ++i) {
      const bool narrow = i % 5 != 0;
      const auto value = narrow ? std::numeric_limits<std::int32_t>::min()
                                : std::numeric_limits<std::int64_t>::max();
      expected.push_back(value);
      wire += bson_element(
          narrow ? '\x10' : '\x12', std::to_string(i),
          little_endian(static_cast<std::uint64_t>(value), narrow ? 4 : 8));
    }
    Record decoded;
    ASSERT_TRUE(
        hosq::detail::parse_value<bson::Reader<>>(decoded, into_doc(wire))
            .is_ok());

    EXPECT_EQ((*decoded.readings), expected);
    // The malformed path still reports the native array-index diagnostic,
    // regardless of whether this byte span is eligible for local collection.
    auto bad = wire + bson_element('\x12', "9999", little_endian(5, 8));
    Record rejected;
    EXPECT_EQ(
        hosq::detail::parse_value<bson::Reader<>>(rejected, into_doc(bad)).code,
        ErrorCode::invalid_token);
  }
}

TEST(BsonTypedArrays, LargeFloatingArraysPreserveWireAndOutputLimits) {
  auto exercise = []<class Number>() -> void {
    using T = typename Number::storage_type;
    struct Record {
      hosq::Field<"a", cursor_test::List<Number>> a;
    };
    const std::array<T, 5> values = {T{-0.0}, T{0.25},
                                     std::numeric_limits<T>::infinity(),
                                     std::numeric_limits<T>::quiet_NaN(),
                                     std::numeric_limits<T>::denorm_min()};
    for (const auto size :
         {100u, 101u, 999u, 1000u, 1001u, 2048u, 9999u, 10000u, 10001u}) {
      SCOPED_TRACE(size);
      Record data;
      std::string items;
      for (unsigned i = 0; i < size; ++i) {
        auto v = values[i % values.size()];
        data.a->push_back(v);
        items += bson_element(
            '\x01', std::to_string(i),
            little_endian(std::bit_cast<std::uint64_t>(static_cast<double>(v)),
                          8));
      }
      std::string out;
      bson::Writer writer(out);
      ASSERT_FALSE(dump(data, writer));
      EXPECT_EQ(out,
                bson_document(bson_element('\x04', "a", bson_document(items))));
      std::string partial;
      bson::Writer<64, 22> limited(partial);
      EXPECT_TRUE(dump(data, limited));
      EXPECT_EQ(limited.error().code, ErrorCode::output_too_large);
      EXPECT_EQ(partial,
                std::string(4, '\0') +
                    bson_element('\x04', "a",
                                 std::string(4, '\0') + items.substr(0, 11)));
    }
  };
  exercise.template operator()<types::Float32>();
  exercise.template operator()<types::Float64>();
}

TEST(BsonTypedArrays, FourDigitIndicesRequireBothPairsAndTerminator) {
  struct Record {
    hosq::Field<"a", cursor_test::List<types::Int32>> a;
  };

  Record data;
  *data.a = std::vector<std::int32_t>(1102, -1);
  std::string wire;
  ASSERT_FALSE(dump<bson::Writer<>>(data, wire));
  for (const auto key : {"1000", "1099", "1100", "1101"}) {
    const auto pos = wire.find(key);
    ASSERT_NE(pos, std::string::npos);
    for (std::size_t byte = 0; byte <= 4; ++byte) {
      auto invalid = wire;
      invalid[pos + byte] ^= 1;
      Record decoded;
      EXPECT_TRUE(hosq::detail::parse_value<bson::Reader<>>(decoded, invalid));
    }
  }
}

TEST(BsonTypedArrays, DoubleIndexBoundaryPreservesBitsAndRejectsWrongKey) {
  struct Record {
    hosq::Field<"a", cursor_test::List<types::Float64>> a;
  };

  constexpr std::array<std::uint64_t, 2> bits = {0x8000000000000000ULL,
                                                 0x7ff8000000000037ULL};
  for (bool wrong_key : {false, true}) {
    std::string items;
    for (unsigned i = 0; i < 105; ++i) {
      const auto key = std::to_string(wrong_key && i == 100 ? 101 : i);
      items += bson_element('\x01', key, little_endian(bits[i % 2], 8));
    }
    const auto wire =
        bson_document(bson_element('\x04', "a", bson_document(items)));
    Record out;
    const auto err = hosq::detail::parse_value<bson::Reader<>>(out, wire);
    if (wrong_key) {
      EXPECT_EQ(err.code, ErrorCode::invalid_token);
    } else {
      ASSERT_TRUE(err.is_ok());
      const auto& values = *out.a;
      ASSERT_EQ(values.size(), 105U);
      for (unsigned i = 0; i < 105; ++i)
        EXPECT_EQ(std::bit_cast<std::uint64_t>(values[i]), bits[i % 2]);
    }
  }
}

TEST(BsonTypedArrays, NativeRecordsMatchFallbackAfterStagedPrefix) {
  struct Row {
    hosq::Field<"name", cursor_test::Text> name;
    hosq::Field<"id", types::Uint64> id;
    hosq::Field<"values", cursor_test::List<types::Int64>> values;
  };

  struct Document {
    hosq::Field<
        "rows",
        cursor_test::List<
            Elem<scan::object | decode::to<Row> | store::assign, encode::value>>>
        rows;
  };

  for (unsigned mode = 0; mode < 12; ++mode) {
    Document doc;
    auto& rows = *doc.rows;
    rows.resize(91);
    for (auto& row : rows) {
      *row.name = "日本";
      *row.id = 42;
      *row.values = std::vector<std::int64_t>{-5, 11};
    }
    if (mode == 1) *rows.back().name = std::string(8192, 'x');
    if (mode == 2) *rows.back().name = std::string(8192, 'x') + "\xff";
    if (mode == 3) *rows.back().id = std::numeric_limits<std::uint64_t>::max();
    if (mode == 4) *rows.back().values = std::vector<std::int64_t>(1001, -1);
    if (mode >= 5 && mode <= 8) {
      // Enter the reservation path and cross multiple decimal index bands.
      *rows.front().name = std::string(4096, 'x');
      *rows.front().values = std::vector<std::int64_t>(1001, -1);
    }
    if (mode == 6) *rows.back().name = std::string("broken") + '\xff';
    if (mode == 7) *rows.back().id = std::numeric_limits<std::uint64_t>::max();
    if (mode == 8) *rows.back().name = std::string(8192, 'y');
    if (mode >= 9) {
      // All rows fit the direct output window. Exercise successful direct
      // writes, then force a late failure and check the original diagnostic.
      std::string unicode;
      for (int i = 0; i < 1024; ++i) unicode += "観!";
      for (auto& row : rows) *row.name = unicode;
      if (mode == 10) (*rows.back().name).back() = '\xff';
      if (mode == 11)
        *rows.back().id = std::numeric_limits<std::uint64_t>::max();
    }
    SCOPED_TRACE(mode);
    std::string staged, normal;
    Error actual, expected;
    {
      bson::Writer<> writer(staged);
      (void)dump(doc, writer);
      actual = writer.error();
    }
    {
      // The bounded writer uses the ordinary field-by-field pipeline.
      bson::Writer<64, 2147483646> writer(normal);
      (void)dump(doc, writer);
      expected = writer.error();
    }
    EXPECT_EQ(staged, normal);
    EXPECT_EQ(actual.code, expected.code);
    EXPECT_EQ(actual.path, expected.path);
    EXPECT_EQ(actual.detail, expected.detail);
    EXPECT_EQ(actual.offset, expected.offset);
  }
}

}  // namespace
