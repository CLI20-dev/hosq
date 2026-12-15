#include <gtest/gtest.h>

#include <array>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;
constexpr auto integer = scan::scalar | decode::integer<int>;
constexpr auto one = integer | match::literal<1>;
constexpr auto text = scan::scalar | decode::string_view;
constexpr auto key_a =
    text |
    match::predicate<[](std::string_view key) -> auto { return key == "a"; }>;
using Plain =
    Elem<scan::array | decode::detail::collect<integer> | store::assign,
         noop_encoder>;
using PlainObject =
    Elem<scan::object | decode::detail::collect<text, integer> | store::assign,
         noop_encoder>;

template <class E, class F>
using Choices = cursor_test::List<types::Variant<E, F>>;

template <class R>
void check_fixed_each() {
  using Fixed = Elem<scan::array | decode::detail::each<one | store::assign, 2>,
                     noop_encoder>;
  Choices<Fixed, Plain> values;
  ASSERT_TRUE(hosq::detail::parse_value<R>(values, "[[1,1],[1,2]]").is_ok());
  EXPECT_EQ(std::get<0>(values->at(0)), (std::array<int, 2>{1, 1}));
  EXPECT_EQ(std::get<1>(values->at(1)), (std::vector<int>{1, 2}));
  for (const auto input : {"[[1]]", "[[1,1,1]]"}) {
    Choices<Fixed, Plain> fallback;
    ASSERT_TRUE(hosq::detail::parse_value<R>(fallback, input).is_ok());
    EXPECT_EQ(fallback->at(0).index(), 1U);
  }
  Choices<Fixed, Plain> invalid;
  EXPECT_FALSE(hosq::detail::parse_value<R>(invalid, R"([[1,"x"]])").is_ok());
  using Empty = Elem<scan::array | decode::detail::each<one | store::assign, 0>,
                     noop_encoder>;
  Choices<Empty, Plain> empty;
  EXPECT_TRUE(hosq::detail::parse_value<R>(empty, "[[]]").is_ok());
  ASSERT_TRUE(hosq::detail::parse_value<R>(empty, "[[1]]").is_ok());
  EXPECT_EQ(empty->at(0).index(), 1U);

  using DynamicObject =
      Elem<scan::object |
               decode::detail::each<key_a | store::assign, one | store::assign>,
           noop_encoder>;
  using FixedObject =
      Elem<scan::object | decode::detail::each<key_a | store::assign,
                                               one | store::assign, 1>,
           noop_encoder>;
  auto check_object = []<class E>() -> auto {
    Choices<E, PlainObject> object;
    ASSERT_TRUE(hosq::detail::parse_value<R>(object, R"([{"a":1}])").is_ok());
    ASSERT_EQ(std::get<0>(object->at(0)).keys().size(), 1U);
    ASSERT_EQ(std::get<0>(object->at(0)).values().size(), 1U);
    EXPECT_EQ(std::get<0>(object->at(0)).keys().at(0), "a");
    EXPECT_EQ(std::get<0>(object->at(0)).values().at(0), 1);
    Choices<E, PlainObject> rejected;
    ASSERT_TRUE(hosq::detail::parse_value<R>(rejected, R"([{"b":2}])").is_ok());
    ASSERT_EQ(std::get<1>(rejected->at(0)).size(), 1U);
    EXPECT_EQ(std::get<1>(rejected->at(0)).entries().at(0).first, "b");
    EXPECT_EQ(std::get<1>(rejected->at(0)).entries().at(0).second, 2);
  };
  check_object.template operator()<DynamicObject>();
  check_object.template operator()<FixedObject>();
}

TEST(MatchCoreAudit, EachMatchingReachesVariantWithoutBoolTerminals) {
  check_fixed_each<json::SimpleReader>();
  check_fixed_each<json::FastReader<>>();
}

struct ElementContextTerminal {
  template <class C>
  auto operator()(C& ctx) const {
    if constexpr (requires { ctx.value(); }) {
      using Storage = std::remove_cvref_t<decltype(ctx.value())>;
      if constexpr (std::same_as<Storage, std::array<int, 1>>) return false;
    }
  }
};

TEST(MatchCoreAudit, FixedEachAnalyzesTheElementContextItInvokes) {
  constexpr auto inner = scan::scalar | decode::detail::number<int> |
                         store::assign | step<ElementContextTerminal>;
  using E = Elem<scan::array | decode::detail::each<inner, 1>, noop_encoder>;
  E value;
  ASSERT_TRUE(
      hosq::detail::parse_value<json::SimpleReader>(value, "[7]").is_ok());
  EXPECT_EQ(value.value()[0], 7);
  ASSERT_TRUE(
      hosq::detail::parse_value<json::FastReader<>>(value, "[8]").is_ok());
  EXPECT_EQ(value.value()[0], 8);
}

struct ConstMatchingTerminal {
  template <class>
  using storage_type = std::monostate;

  template <class C>
    requires(!std::is_const_v<C>)
  void operator()(C&) const {}

  template <class C>
  auto operator()(const C& ctx) const {
    return match::predicate<[]() -> auto { return false; }>.invoke(ctx);
  }
};

TEST(MatchCoreAudit, SelectedConstOverloadPreservesItsMatchingTerminal) {
  using E = Elem<step<ConstMatchingTerminal>, noop_encoder>;
  E value;
  json::SimpleReader reader;
  json::SimpleReader::state_type state;
  DecodeContext<E::storage_type, json::SimpleReader> ctx{value.storage(), reader,
                                                         state};
  static_assert(std::same_as<decltype(value.decode(ctx)), MatchResult<void>>);
  EXPECT_FALSE(value.decode(ctx).matched());
  EXPECT_FALSE(value.decode(std::as_const(ctx)).matched());

  Choices<E, types::Int64> choices;
  ASSERT_TRUE(
      hosq::detail::parse_value<json::SimpleReader>(choices, "[7]").is_ok());
  EXPECT_EQ(std::get<1>(choices->at(0)), 7);
}

TEST(MatchCoreAudit, CoreInvocationAndAnalysisAgreeForFalseDataAndNoInputMatch) {
  struct Context {
    int calls = 0;
  } ctx;

  const Context const_ctx;
  constexpr auto yes = match::predicate<[]() -> auto { return true; }>;
  constexpr auto no = match::predicate<[]() -> auto { return false; }>;
  constexpr auto produce_false =
      action<void, bool, []() -> auto { return false; }>;
  constexpr auto accept_false =
      match::predicate<[](bool x) -> auto { return !x; }>;
  constexpr auto consume =
      mutable_action<bool, void, [](bool x, Context& c) -> auto {
        EXPECT_FALSE(x);
        ++c.calls;
      }>;
  constexpr auto pipeline = produce_false | accept_false | consume;
  using P = decltype(pipeline);
  static_assert(std::same_as<P::final_output_type<void, Context>,
                             decltype(pipeline.invoke(ctx))>);
  static_assert(std::same_as<decltype(pipeline.invoke(ctx)), MatchResult<void>>);
  EXPECT_TRUE(pipeline.invoke(ctx).matched());
  EXPECT_EQ(ctx.calls, 1);
  EXPECT_FALSE((no | produce_false | consume).invoke(ctx).matched());
  EXPECT_EQ(ctx.calls, 1);
  const auto false_payload = (yes | produce_false).invoke(const_ctx);
  static_assert(std::same_as<std::remove_cvref_t<decltype(false_payload)>,
                             MatchResult<bool>>);
  EXPECT_TRUE(false_payload.matched());
  EXPECT_FALSE(false_payload.value());
  const auto transformed =
      (match::literal<false> |
       action<bool, int, [](bool x) -> auto { return x ? 1 : 2; }>)
          .invoke(false, const_ctx);
  EXPECT_TRUE(transformed.matched());
  EXPECT_EQ(transformed.value(), 2);
}

}  // namespace
