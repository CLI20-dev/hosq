#include <gtest/gtest.h>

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
      cursor_test::List<Elem<
          scan::scalar | decode::detail::number<T> | store::assign, Encoder>>>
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
      W wa(a), wb(b);
      ASSERT_EQ(dump(fast, wa).code, dump(ordinary, wb).code);
      const auto ea = wa.error(), eb = wb.error();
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
                               bson::Writer<2, 34>, msgpack::Writer<2, 34>,
                               cbor::Writer<2, 34>, bson::Writer<1>,
                               msgpack::Writer<1>, cbor::Writer<1>>;
TYPED_TEST_SUITE(RealArrays, Writers);

TYPED_TEST(RealArrays, MatchesOrdinaryWireAndErrors) {
  check_arrays<TypeParam, float>();
  check_arrays<TypeParam, double>();
}

}  // namespace
