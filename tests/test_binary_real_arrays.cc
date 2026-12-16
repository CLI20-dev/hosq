#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;

// An explicit identity step forces the ordinary per-element pipeline.
struct ScalarPath {
  template <class T>
  auto operator()(T t) const -> T {
    return t;
  }
};

template <class T, auto Encoder>
struct Document {
  hosq::Field<
      "samples",
      cursor_test::List<Elem<scan::scalar | decode::detail::number<T> | store::assign, Encoder>>>
      values;
};

template <class W, class T>
void check_arrays() {
  for (const unsigned n : {0, 1, 9, 10, 11, 15, 16, 23, 24, 99, 100, 101, 512}) {
    SCOPED_TRACE(n);
    Document<T, encode::value> fast;
    auto& values = *fast.values;
    for (unsigned i = 0; i < n; ++i) {
      switch (i % 6) {
        case 0:
          values.push_back(T(-0.0));
          break;
        case 1:
          values.push_back(std::numeric_limits<T>::infinity());
          break;
        case 2:
          values.push_back(-std::numeric_limits<T>::infinity());
          break;
        case 3:
          values.push_back(std::numeric_limits<T>::quiet_NaN());
          break;
        case 4:
          values.push_back(std::numeric_limits<T>::denorm_min());
          break;
        default:
          values.push_back(static_cast<T>(static_cast<int>(i) - 127) / 7);
          break;
      }
    }
    Document<T, step<ScalarPath> | encode::value> ordinary;
    *ordinary.values = values;
    std::string a("prefix"), b(a);
    {
      const auto ea = hosq::dump<W>(fast, a);
      const auto eb = hosq::dump<W>(ordinary, b);
      EXPECT_EQ(ea.code, eb.code);
      EXPECT_EQ(ea.offset, eb.offset);
      EXPECT_EQ(ea.path, eb.path);
      EXPECT_EQ(ea.detail, eb.detail);
    }
    EXPECT_EQ(a, b);
  }
}

template <class W>
class RealArrays : public testing::Test {};

using Writers = testing::Types<bson::Writer<>, msgpack::Writer<>, cbor::Writer<>,
                               bson::Writer<2, 34>, msgpack::Writer<2, 34>, cbor::Writer<2, 34>,
                               bson::Writer<1>, msgpack::Writer<1>, cbor::Writer<1>>;
TYPED_TEST_SUITE(RealArrays, Writers);

TYPED_TEST(RealArrays, MatchesOrdinaryWireAndErrors) {
  check_arrays<TypeParam, float>();
  check_arrays<TypeParam, double>();
}

using namespace std::string_literals;
using SmallCbor = cbor::Writer<cbor::WriterOptions{.shortest_numbers = true}>;
using SmallPack = msgpack::Writer<msgpack::WriterOptions{.shortest_numbers = true}>;
using SmallBson = bson::Writer<bson::WriterOptions{.shortest_numbers = true}>;

template <class W>
auto wire(const auto& input) -> std::string {
  std::string out;
  EXPECT_FALSE(hosq::dump<W>(input, out));
  return out;
}

TEST(ShortestNumbers, ExactWidthsAndSignedZero) {
  struct Row {
    Field<"v", types::Array<types::Float64>> values;
  } row;

  const std::array values{-0., 0x1p-24, 65504., 0x1p-25, 0x1p-149, 0x1p-150, 1.0000000000000002};
  *row.values = values;
  const std::string cbor_bytes =
      "\xa1\x61v\x87\xf9\x80\x00\xf9\x00\x01\xf9\x7b\xff"
      "\xfa\x33\x00\x00\x00\xfa\x00\x00\x00\x01"
      "\xfb\x36\x90\x00\x00\x00\x00\x00\x00\xfb\x3f\xf0\x00\x00\x00\x00\x00\x01"s;
  EXPECT_EQ(wire<SmallCbor>(row), cbor_bytes);
  EXPECT_EQ(wire<cbor::Writer<>>(row).size(), 4 + 7 * 9);
  EXPECT_EQ(wire<SmallPack>(row).size(), 4 + 5 * 5 + 2 * 9);
  EXPECT_EQ(wire<msgpack::Writer<>>(row).size(), 4 + 7 * 9);
}

TEST(ShortestNumbers, PackedArraysKeepTheirDeclaredWidth) {
  struct Row {
    Field<"v", cbor::TypedArray<types::Float64>> values;
  } row;

  const std::array values{1., 1.5};
  *row.values = values;
  EXPECT_EQ(wire<SmallCbor>(row), wire<cbor::Writer<>>(row));
}

TEST(ShortestNumbers, BoundedOutputCountsActualBytes) {
  struct Row {
    Field<"v", types::Float32> value;
  } row;

  *row.value = 1.5f;
  constexpr cbor::WriterOptions options{.shortest_numbers = true};
  using Fits = cbor::Writer<options, 6>;
  using TooSmall = cbor::Writer<options, 5>;
  EXPECT_EQ(wire<Fits>(row), "\xa1\x61v\xf9\x3e\x00"s);
  std::string out;
  EXPECT_EQ(dump<TooSmall>(row, out).code, ErrorCode::output_too_large);
}

TEST(ShortestNumbers, DomAndTypedValuesUseTheSamePolicy) {
  auto dom = Dom::object();
  ASSERT_TRUE(dom["x"].try_set(1.5));
  EXPECT_EQ(wire<SmallCbor>(dom), "\xa1\x61x\xf9\x3e\x00"s);
  EXPECT_EQ(wire<SmallPack>(dom), "\x81\xa1x\xca\x3f\xc0\x00\x00"s);

  struct Row {
    Field<"x", types::Int64> x;
  } row;

  for (const auto value : {-2147483649LL, -2147483648LL, 0LL, 2147483647LL, 2147483648LL}) {
    *row.x = value;
    ASSERT_TRUE(dom["x"].try_set(static_cast<std::int64_t>(value)));
    const auto bytes = wire<SmallBson>(row);
    ASSERT_EQ(bytes, wire<SmallBson>(dom));
    ASSERT_GE(bytes.size(), 5u);
    EXPECT_EQ(bytes[4], value >= -2147483648LL && value <= 2147483647LL ? 0x10 : 0x12);
    EXPECT_EQ(wire<bson::Writer<>>(dom)[4], 0x12);
  }
}

}  // namespace
