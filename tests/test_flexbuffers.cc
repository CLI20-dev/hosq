#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;

// FlexBuffers maps store keys sorted lexicographically; ordered schemas
// match sorted key order while named fields accept any key order.
struct FlexPayload {
  hosq::Field<"big", types::Uint64> big;
  hosq::Field<"name", cursor_test::Text> name;
  hosq::Field<"neg", types::Int64> neg;
  hosq::Field<"none", types::Null> none;
  hosq::Field<"ok", types::Bool> ok;
  hosq::Field<"ratio", types::Float64> ratio;
  hosq::Field<"values", cursor_test::List<types::Int64>> values;
};

struct FlexRecord {
  hosq::Field<"id", types::Uint64> id;
  hosq::Entry<hosq::Key<"payload">,
              Elem<scan::object | decode::to<FlexPayload> | store::assign,
                   encode::value>>
      payload;
};

TEST(FlexBuffersWriter, RoundTripsStructuredRecordsAndUnsortedKeys) {
  cursor_test::List<
      Elem<scan::object | decode::to<FlexRecord> | store::assign, encode::value>>
      src;
  for (std::size_t i = 0; i < 16; ++i) {
    FlexRecord r;
    *r.id = 500 + i;
    *r.payload->name = "flex_" + std::to_string(i);
    *r.payload->neg = -static_cast<std::int64_t>(i * 1000 + 7);
    *r.payload->big = std::uint64_t{1} << 60;
    *r.payload->ratio = static_cast<double>(i) * 0.125 + 0.5;
    *r.payload->ok = (i % 2) == 0;
    *r.payload->none = nullptr;
    *r.payload->values = std::vector<std::int64_t>{
        -100000, -1, 0, 42, std::numeric_limits<std::int64_t>::max()};
    src.value().push_back(std::move(r));
  }

  std::string out;
  flexbuffers::Writer<> writer(out);
  ASSERT_FALSE(dump(src, writer));

  cursor_test::List<
      Elem<scan::object | decode::to<FlexRecord> | store::assign, encode::value>>
      dst;
  const auto err = hosq::detail::parse_value<flexbuffers::Reader<>>(dst, out);
  ASSERT_FALSE(err) << err.detail;
  ASSERT_EQ(dst.value().size(), 16U);
  EXPECT_EQ(*dst.value()[0].id, 500U);
  EXPECT_EQ(*dst.value()[15].id, 515U);
  EXPECT_EQ(*dst.value()[15].payload->name, "flex_15");
  EXPECT_EQ(*dst.value()[15].payload->neg, -15007);
  EXPECT_EQ(*dst.value()[15].payload->big, std::uint64_t{1} << 60);
  EXPECT_DOUBLE_EQ(*dst.value()[15].payload->ratio, 2.375);
  EXPECT_FALSE(*dst.value()[15].payload->ok);
  EXPECT_EQ(*dst.value()[0].payload->values,
            (std::vector<std::int64_t>{
                -100000, -1, 0, 42, std::numeric_limits<std::int64_t>::max()}));
}

TEST(FlexBuffersReader, ProjectionSkipsUnknownNestedInConstantTime) {
  std::string raw;
  {
    flexbuffers::Writer<> w(raw);
    ASSERT_TRUE(w.write({0, TokenType::ObjectBegin, 0}).empty());
    ASSERT_TRUE(w.write_string("z_extra"));
    ASSERT_TRUE(w.write({0, TokenType::ArrayBegin, 0}).empty());
    ASSERT_TRUE(w.write_number(1));
    ASSERT_TRUE(w.write_string("deep"));
    ASSERT_TRUE(w.write({0, TokenType::ArrayEnd, 0}).empty());
    ASSERT_TRUE(w.write_string("a_id"));
    ASSERT_TRUE(w.write_number(999));
    ASSERT_TRUE(w.write({0, TokenType::ObjectEnd, 0}).empty());
    ASSERT_TRUE(w.write({0, TokenType::End, 0}).empty());
  }

  struct Proj {
    Entry<Key<"a_id">,
          Elem<scan::scalar | decode::detail::number<std::uint64_t> |
                   store::assign,
               noop_encoder>>
        id;
    Field<"z_extra", Elem<decode::skip, noop_encoder>> z_extra;
  };

  Proj proj;
  const auto err = hosq::detail::parse_value<flexbuffers::Reader<>>(proj, raw);
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(*proj.id, 999U);

  // Truncated buffer is rejected cleanly.
  EXPECT_TRUE(
      hosq::detail::parse_value<flexbuffers::Reader<>>(proj, raw.substr(0, 2)));
  EXPECT_TRUE(hosq::detail::parse_value<flexbuffers::Reader<>>(proj, ""));
}

TEST(FlexBuffersReader, VariableSignedArrayBulkAndMixedFallback) {
  struct Doc {
    hosq::Field<"a", cursor_test::List<types::Int32>> a;
  };

  for (const auto low : {std::int32_t{-128}, std::int32_t{-32768},
                         std::numeric_limits<std::int32_t>::min()}) {
    const std::vector<std::int32_t> values{low, -3, -2, -1, 0, 1, 2, 7, 8};
    Doc src;
    *src.a = values;
    std::string raw;
    flexbuffers::Writer<> writer(raw);
    ASSERT_FALSE(dump(src, writer));
    Doc dst;
    const auto err = hosq::detail::parse_value<flexbuffers::Reader<>>(dst, raw);
    ASSERT_FALSE(err) << err.detail;
    EXPECT_EQ(*dst.a, values);
  }

  std::string raw;
  flexbuffers::Writer<> writer(raw);
  ASSERT_TRUE(writer.write({0, TokenType::ObjectBegin, 0}).empty());
  ASSERT_TRUE(writer.write_string("a"));
  ASSERT_TRUE(writer.write({0, TokenType::ArrayBegin, 0}).empty());
  for (int i = -4; i < 4; ++i) ASSERT_TRUE(writer.write_number(i));
  ASSERT_TRUE(writer.write_number(std::uint32_t{99}));
  ASSERT_TRUE(writer.write({0, TokenType::ArrayEnd, 0}).empty());
  ASSERT_TRUE(writer.write({0, TokenType::ObjectEnd, 0}).empty());
  ASSERT_TRUE(writer.write({0, TokenType::End, 0}).empty());
  Doc mixed;
  const auto err = hosq::detail::parse_value<flexbuffers::Reader<>>(mixed, raw);
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(*mixed.a,
            (std::vector<std::int32_t>{-4, -3, -2, -1, 0, 1, 2, 3, 99}));
}

TEST(FlexBuffersReader, ShortAndWideSignedArraysPreserveBounds) {
  struct I64 {
    hosq::Field<"a", cursor_test::List<types::Int64>> a;
  };

  struct I32 {
    hosq::Field<"a", cursor_test::List<types::Int32>> a;
  };

  using I = std::int64_t;
  const std::vector<I> values{std::numeric_limits<I>::min(), -1, 0,
                              std::numeric_limits<I>::max()};
  for (unsigned repeat : {1U, 8U}) {
    std::vector<I> wide;
    for (unsigned j = 0; j < repeat; ++j)
      wide.insert(wide.end(), values.begin(), values.end());
    I64 src;
    *src.a = wide;
    std::string raw;
    flexbuffers::Writer<> wr(raw);
    ASSERT_FALSE(dump(src, wr));
    I64 dst;
    EXPECT_FALSE(hosq::detail::parse_value<flexbuffers::Reader<>>(dst, raw));
    EXPECT_EQ(*dst.a, wide);
    I32 narrow;
    EXPECT_TRUE(hosq::detail::parse_value<flexbuffers::Reader<>>(narrow, raw));
  }
}

TEST(FlexBuffersReader, MixedIntegerTagsContinueAfterSignedQuartet) {
  std::string raw;
  flexbuffers::Writer<> writer(raw);
  ASSERT_TRUE(writer.write({0, TokenType::ObjectBegin, 0}).empty());
  ASSERT_TRUE(writer.write_string("a"));
  ASSERT_TRUE(writer.write({0, TokenType::ArrayBegin, 0}).empty());
  for (int v : {-4, -3, -2, -1}) ASSERT_TRUE(writer.write_number(v));
  ASSERT_TRUE(writer.write_number(std::uint64_t{11}));
  for (int v : {12, 13, 14, 15}) ASSERT_TRUE(writer.write_number(v));
  ASSERT_TRUE(writer.write({0, TokenType::ArrayEnd, 0}).empty());
  ASSERT_TRUE(writer.write({0, TokenType::ObjectEnd, 0}).empty());
  ASSERT_TRUE(writer.write({0, TokenType::End, 0}).empty());

  struct Doc {
    hosq::Field<"a", cursor_test::List<types::Int64>> a;
  } doc;

  ASSERT_FALSE(hosq::detail::parse_value<flexbuffers::Reader<>>(doc, raw));
  EXPECT_EQ(*doc.a,
            (std::vector<std::int64_t>{-4, -3, -2, -1, 11, 12, 13, 14, 15}));
}

TEST(FlexBuffersWriter, BulkSignedArrayMatchesElementwiseWireAtAllWidths) {
  using I = std::int64_t;
  const std::vector<std::vector<I>> cases{
      {},
      {0, -128, 127},
      {-129, 128},
      {-32769, 32768},
      {std::numeric_limits<I>::min(), std::numeric_limits<I>::max()},
      std::vector<I>(256, 1)};
  for (const auto& values : cases) {
    std::string bulk, scalar;
    flexbuffers::Writer<> a(bulk), b(scalar);
    ASSERT_TRUE(a.write_number_array(std::span<const I>(values)));
    ASSERT_TRUE(a.write({0, TokenType::End, 0}).empty());
    ASSERT_TRUE(b.write({0, TokenType::ArrayBegin, 0}).empty());
    for (I v : values) ASSERT_TRUE(b.write_number(v));
    ASSERT_TRUE(b.write({0, TokenType::ArrayEnd, 0}).empty());
    ASSERT_TRUE(b.write({0, TokenType::End, 0}).empty());
    EXPECT_EQ(bulk, scalar);
  }
}

TEST(FlexBuffersWriter, BinaryBlobRoundTrip) {
  struct BlobDoc {
    hosq::Field<"bin", types::Bytes> bin;
  };

  BlobDoc src;
  *src.bin = BytesValue{.value = {std::byte{0xde}, std::byte{0xad},
                                  std::byte{0xbe}, std::byte{0xef}},
                        .subtype = 0};

  std::string raw;
  flexbuffers::Writer<> w(raw);
  ASSERT_FALSE(dump(src, w));

  BlobDoc dst;
  const auto err = hosq::detail::parse_value<flexbuffers::Reader<>>(dst, raw);
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(dst.bin->value, src.bin->value);
}

TEST(FlexBuffersWriter, ReserveLongTypedRecordsPreservesWireAndErrors) {
  struct Row {
    hosq::Field<"name", cursor_test::Text> name;
    hosq::Field<"id", types::Uint64> id;
    hosq::Field<"values", cursor_test::List<types::Int64>> values;
  };

  using Rows = cursor_test::List<
      Elem<scan::object | decode::to<Row> | store::assign, encode::value>>;
  constexpr auto kLimit = std::numeric_limits<std::size_t>::max() - 1;
  const auto encode = []<class W>(const Rows& src) -> auto {
    std::string out;
    W writer(out);
    (void)dump(src, writer);
    return std::pair{out, writer.error()};
  };
  for (const std::size_t count : {31u, 32u, 101u}) {
    Rows src;
    auto& rows = *src;
    rows.resize(count);
    for (std::size_t i = 0; i < rows.size(); ++i) {
      *rows[i].name = std::string(4096, 'a') + "日本";
      *rows[i].id = i;
      *rows[i].values = std::vector<std::int64_t>(i % 19, INT64_MIN);
    }
    for (bool malformed : {false, true}) {
      SCOPED_TRACE(count);
      SCOPED_TRACE(malformed);
      if (malformed) (*rows.back().name).push_back(static_cast<char>(0xff));
      const auto [actual, actual_error] =
          encode.template operator()<flexbuffers::Writer<>>(src);
      const auto [expected, expected_error] =
          encode.template operator()<flexbuffers::Writer<64, kLimit>>(src);
      EXPECT_EQ(actual, expected);
      EXPECT_EQ(actual_error.code, expected_error.code);
      EXPECT_EQ(actual_error.offset, expected_error.offset);
      EXPECT_EQ(actual_error.detail, expected_error.detail);
      EXPECT_EQ(actual_error.path, expected_error.path);
      EXPECT_EQ(actual_error.code,
                malformed ? ErrorCode::invalid_utf8 : ErrorCode::ok);
    }
  }
}

}  // namespace
