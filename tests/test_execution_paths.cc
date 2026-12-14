#include <gtest/gtest.h>

#include <concepts>
#include <string>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/types.hh"
#include "support/cursor_values.hh"

namespace {

namespace t = hosq::types;
namespace d = hosq::detail;

#ifdef HOSQ_TEST_ONLY_SLOW_PATH
constexpr bool specialized = false;
#else
constexpr bool specialized = true;
#endif

// Keep the list independent of the optimizer's pattern matching. Losing a
// specialization must fail even if a whole-document shortcut hides the call.
template <class E>
consteval auto check_paths() -> bool {
  using Read = typename E::decoder_type;
  using Write = typename E::encoder_type;
  static_assert(d::standard_decoder<Read>);
  static_assert(d::standard_encoder<Write>);
  static_assert(requires { typename d::StoredDecoder<Read>::generic; } !=
                specialized);
  static_assert(requires { typename d::StoredEncoder<Write>::generic; } !=
                specialized);
  return true;
}

template <class E>
consteval auto check_element() -> bool {
  return check_paths<E>() &&
         check_paths<typename hosq::Field<"x", E>::value_type>() &&
         check_paths<typename hosq::Optional<"x", E>::value_type>() &&
         check_paths<typename hosq::Default<"x", E>::value_type>();
}

template <class... Elements>
consteval auto check_all() -> bool {
  return (check_element<Elements>() && ...);
}

static_assert(
    check_all<cursor_test::Text, t::Int8, t::Int16, t::Int32, t::Int64, t::Uint8,
              t::Uint16, t::Uint32, t::Uint64, t::Float32, t::Float64, t::Bool,
              t::Null, t::Bytes, t::Instant, t::OffsetDateTime, t::LocalDateTime,
              t::LocalDate, t::LocalTime, t::Decimal128, t::ObjectId,
              t::BsonTimestamp, t::Extension,
              cursor_test::List<cursor_test::Text>,
              t::Mapping<cursor_test::Text, cursor_test::List<t::Bool>>,
              t::Variant<t::Int32, cursor_test::Text>>());

using Reader = hosq::json::Reader<>;
static_assert(
    std::same_as<d::ActiveEntryInput<Reader>, hosq::ext::EntryInput<Reader>> ==
    specialized);

// Simulate a standard type whose optimizer has been removed.
struct MissingSpecialization {
  static void invoke(int&) {}

  static void invoke(const int&, int&) {}
};

}  // namespace

template <>
inline constexpr bool hosq::detail::standard_decoder<MissingSpecialization> =
    true;

template <>
inline constexpr bool hosq::detail::standard_encoder<MissingSpecialization> =
    true;

namespace {

static_assert(d::standard_decoder<MissingSpecialization>);
static_assert(d::standard_encoder<MissingSpecialization>);

template <class Pipe>
concept HasDecoder = requires(int& ctx) { d::StoredDecoder<Pipe>::invoke(ctx); };

template <class Pipe>
concept HasEncoder =
    requires(int& ctx) { d::StoredEncoder<Pipe>::invoke(0, ctx); };

#ifdef HOSQ_TEST_ONLY_FAST_PATH
static_assert(!HasDecoder<MissingSpecialization>);
static_assert(!HasEncoder<MissingSpecialization>);
#else
static_assert(HasDecoder<MissingSpecialization>);
static_assert(HasEncoder<MissingSpecialization>);
#endif

TEST(ExecutionPaths, NestedValuesAndEscapedKeys) {
  struct Record {
    hosq::Field<"names", cursor_test::List<cursor_test::Text>> names;
    hosq::Optional<"value", t::Variant<t::Int32, t::Bool>> value;
    hosq::Default<"label", cursor_test::Text> label{"guest"};
  };

  Record value;
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(
      value, R"({"value":true,"n\u0061mes":["A\nB","C"]})"));
  EXPECT_EQ(value.names->at(0), "A\nB");
  std::string out;
  ASSERT_FALSE(hosq::dump<hosq::json::Writer<>>(value, out));
  EXPECT_EQ(out, R"({"names":["A\nB","C"],"value":true,"label":"guest"})");
}

}  // namespace
