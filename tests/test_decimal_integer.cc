#include <gtest/gtest.h>

#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <random>
#include <string_view>
#include <type_traits>

#include "hosq/detail/conversion/decimal/integer.hh"

namespace {

template <class T>
void expect_decimal(T value) {
  constexpr auto width =
      std::numeric_limits<T>::digits10 + 1 + std::is_signed_v<T>;
  std::array<char, width> expected{};
  std::array<char, width + 2> actual{};
  auto* const start = actual.data() + 1;
  const auto reference =
      std::to_chars(expected.data(), expected.data() + width, value);
  ASSERT_EQ(reference.ec, std::errc{});
  const auto* const end = hosq::detail::decimal_integer::write(start, value);
  EXPECT_EQ(std::string_view(start, end),
            std::string_view(expected.data(), reference.ptr));
  EXPECT_EQ(actual.front(), '\0');
  EXPECT_EQ(actual.back(), '\0');
}

TEST(DecimalInteger, MatchesToCharsAtBoundaries) {
  for (auto n : std::array<std::int64_t, 4>{INT64_MIN, INT64_MAX, 0, -1})
    expect_decimal(n);
  expect_decimal(UINT64_MAX);
  expect_decimal(INT32_MIN);
  expect_decimal(INT32_MAX);
  expect_decimal(UINT32_MAX);
  for (std::uint64_t ten = 1;; ten *= 10) {
    for (auto n : {ten - 1, ten, ten + 1}) {
      expect_decimal(n);
      if (n <= static_cast<std::uint64_t>(INT64_MAX)) {
        expect_decimal(static_cast<std::int64_t>(n));
        expect_decimal(-static_cast<std::int64_t>(n));
      }
    }
    if (ten == 10'000'000'000'000'000'000ull) break;
  }
}

TEST(DecimalInteger, MatchesToCharsForRandomAndShortIntegers) {
  // Fixed seed keeps this regression corpus reproducible.
  // NOLINTNEXTLINE(bugprone-random-generator-seed)
  std::mt19937_64 generator(74438);
  for (unsigned n = 0; n < 4096; ++n) {
    const auto v = generator();
    expect_decimal(v);
    expect_decimal(static_cast<std::int64_t>(v));
    expect_decimal(static_cast<std::uint32_t>(v));
    expect_decimal(static_cast<std::int32_t>(v));
    expect_decimal(static_cast<std::uint16_t>(v));
    expect_decimal(static_cast<std::int16_t>(v));
  }
}

}  // namespace
