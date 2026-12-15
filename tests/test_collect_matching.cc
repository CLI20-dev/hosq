#include <gtest/gtest.h>

#include <array>
#include <concepts>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;
constexpr auto integer = scan::scalar | decode::integer<int>;
constexpr auto one = integer | match::literal<1>;
constexpr auto key = scan::scalar | decode::string_view;
constexpr auto key_a =
    key |
    match::predicate<[](std::string_view text) -> auto { return text == "a"; }>;
template <auto P>
using Value = Elem<P | store::assign, encode::value>;
using Plain = Value<scan::array | decode::detail::collect<integer>>;
using Dynamic = Value<scan::array | decode::detail::collect<one>>;
using Fixed = Value<scan::array | decode::detail::collect<one, 2>>;
using Object = Value<scan::object | decode::detail::collect<key, one>>;
using FixedObject =
    Value<scan::object | decode::detail::collect<key_a, integer, 2>>;
using BothObject = Value<scan::object | decode::detail::collect<key_a, one>>;
using PlainObject = Value<scan::object | decode::detail::collect<key, integer>>;
using Nested =
    Value<scan::array |
          decode::detail::collect<scan::array | decode::detail::collect<one>>>;
template <auto P>
using Terminal = detail::pipeline_terminal_t<
    detail::pipeline_analysis_t<detail::PipelineVerificationMode::no_storage,
                                detail::PipelineDecodeAnalysisContext, void,
                                std::remove_cvref_t<decltype(P)>>>;
static_assert(std::same_as<Terminal<scan::array | decode::detail::collect<one>>,
                           MatchResult<std::vector<int>>>);
static_assert(
    std::same_as<Terminal<scan::array | decode::detail::collect<one, 2>>,
                 MatchResult<std::array<int, 2>>>);
static_assert(
    std::same_as<Terminal<scan::object | decode::detail::collect<key, one>>,
                 MatchResult<MappingValue<std::string_view, int>>>);
static_assert(std::same_as<Terminal<scan::object |
                                    decode::detail::collect<key_a, integer, 2>>,
                           MatchResult<MappingValue<std::string_view, int, 2>>>);
static_assert(std::same_as<Dynamic::decoder_terminal, MatchResult<void>>);
static_assert(std::same_as<Fixed::decoder_terminal, MatchResult<void>>);
static_assert(
    std::same_as<std::remove_cvref_t<decltype(std::declval<Dynamic&>().value())>,
                 std::vector<int>>);
static_assert(
    std::same_as<std::remove_cvref_t<decltype(std::declval<Fixed&>().value())>,
                 std::array<int, 2>>);
static_assert(
    std::same_as<std::remove_cvref_t<decltype(std::declval<Object&>().value())>,
                 MappingValue<std::string_view, int>>);
static_assert(
    std::same_as<
        std::remove_cvref_t<decltype(std::declval<FixedObject&>().value())>,
        MappingValue<std::string_view, int, 2>>);
static_assert(std::same_as<Plain::decoder_terminal, void>);

template <class Candidate, class Fallback>
using Choices = cursor_test::List<types::Variant<Candidate, Fallback>>;

struct FalsePayload {
  auto operator()(int) const -> bool { return false; }
};

struct RejectWithError {
  template <class C>
  auto operator()(int, C& ctx) const -> bool {
    ctx.reader().report_error(
        ctx.reader_state(),
        {ErrorCode::validation_failed, 17, "collect recorded rejection"});
    return false;
  }
};

struct OwnedPayload {
  auto operator()(int n) const -> std::unique_ptr<int> {
    return std::make_unique<int>(n);
  }
};

struct FalseKey {
  auto operator()(std::string_view) const -> bool { return false; }
};

template <class R>
void payload_cases() {
  using Owned =
      Value<scan::array | decode::detail::collect<one | step<OwnedPayload>>>;
  Choices<Owned, Plain> owned;
  ASSERT_TRUE(hosq::detail::parse_value<R>(owned, "[[1,1]]").is_ok());
  ASSERT_EQ(std::get<0>(owned->at(0)).size(), 2U);
  EXPECT_EQ(*std::get<0>(owned->at(0)).at(0), 1);
  EXPECT_EQ(*std::get<0>(owned->at(0)).at(1), 1);
  Choices<Owned, Plain> rejected;
  ASSERT_TRUE(hosq::detail::parse_value<R>(rejected, "[[1,2]]").is_ok());
  EXPECT_EQ(std::get<1>(rejected->at(0)), (std::vector<int>{1, 2}));
  using BoolKeys =
      Value<scan::object | decode::detail::collect<key | step<FalseKey>, one>>;
  Choices<BoolKeys, PlainObject> bool_keys;
  ASSERT_TRUE(hosq::detail::parse_value<R>(bool_keys, "[{\"a\":1}]").is_ok());
  EXPECT_EQ(std::get<0>(bool_keys->at(0)).entries(),
            (std::vector<std::pair<bool, int>>{{false, 1}}));
  using BoolValues =
      Value<scan::object |
            decode::detail::collect<key_a, integer | step<FalsePayload>, 1>>;
  Choices<BoolValues, PlainObject> bool_values;
  ASSERT_TRUE(hosq::detail::parse_value<R>(bool_values, "[{\"a\":1}]").is_ok());
  EXPECT_FALSE(std::get<0>(bool_values->at(0)).entries().at(0).second);
}

TEST(CollectMatching, MoveOnlyPayloadsAndMixedBoolObjectOperands) {
  payload_cases<json::SimpleReader>();
  payload_cases<json::FastReader<>>();
}

template <class R, class C>
void arrays() {
  Choices<C, Plain> accepted;
  ASSERT_TRUE(hosq::detail::parse_value<R>(accepted, "[[1,1]]").is_ok());
  EXPECT_EQ(std::get<0>(accepted->at(0)).at(0), 1);
  EXPECT_EQ(std::get<0>(accepted->at(0)).at(1), 1);

  Choices<C, Plain> rejected;
  const auto rejected_error = hosq::detail::parse_value<R>(rejected, "[[1,2]]");
  ASSERT_TRUE(rejected_error.is_ok()) << rejected_error.detail;
  EXPECT_EQ(std::get<1>(rejected->at(0)), (std::vector<int>{1, 2}));
}

template <class R>
void json_cases() {
  SCOPED_TRACE(
      (std::same_as<R, json::SimpleReader> ? "SimpleReader" : "FastReader"));
  arrays<R, Dynamic>();
  arrays<R, Fixed>();
  Choices<Nested, Value<scan::array |
                        decode::detail::collect<
                            scan::array | decode::detail::collect<integer>>>>
      nested;
  ASSERT_TRUE(hosq::detail::parse_value<R>(nested, "[[[1,1],[1,2]]]").is_ok());
  EXPECT_EQ(std::get<1>(nested->at(0)),
            (std::vector<std::vector<int>>{{1, 1}, {1, 2}}));
  for (const auto input : {"[[1]]", "[[1,1,1]]"}) {
    Choices<Fixed, Plain> value;
    ASSERT_TRUE(hosq::detail::parse_value<R>(value, input).is_ok());
    EXPECT_EQ(value->at(0).index(), 1U);
  }
  using Empty = Value<scan::array | decode::detail::collect<one, 0>>;
  Choices<Empty, Plain> empty;
  EXPECT_TRUE(hosq::detail::parse_value<R>(empty, "[[]]").is_ok());
  ASSERT_TRUE(hosq::detail::parse_value<R>(empty, "[[1]]").is_ok());
  EXPECT_EQ(empty->at(0).index(), 1U);
  for (const auto input :
       {"[[1,\"x\"]]", "[[1,]", "[[1,999999999999999999999999999999]]"}) {
    Choices<Dynamic, Plain> value;
    const auto error = hosq::detail::parse_value<R>(value, input);
    EXPECT_FALSE(error.is_ok());
  }
  using Validated =
      Value<scan::array | decode::detail::collect<integer | validate::min<1> |
                                                  match::literal<1>>>;
  Choices<Validated, Plain> validation;
  ASSERT_TRUE(hosq::detail::parse_value<R>(validation, "[[1,0]]").is_ok());
  EXPECT_EQ(validation->at(0).index(), 1U);

  using Hard =
      Value<scan::array | decode::detail::collect<
                              integer | match::predicate<RejectWithError{}>>>;
  Choices<Hard, Plain> hard;
  const auto hard_error = hosq::detail::parse_value<R>(hard, "[[1,2]]");
  ASSERT_TRUE(hard_error.is_ok());
  EXPECT_EQ(hard->at(0).index(), 1U);
  using FalseData =
      Value<scan::array | decode::detail::collect<one | step<FalsePayload>>>;
  Choices<FalseData, Plain> false_data;
  ASSERT_TRUE(hosq::detail::parse_value<R>(false_data, "[[1,1]]").is_ok());
  EXPECT_EQ(std::get<0>(false_data->at(0)), (std::vector<bool>{false, false}));

  using Bools =
      Value<scan::array |
            decode::detail::collect<scan::scalar | decode::typed_boolean>>;
  Bools booleans;
  ASSERT_TRUE(hosq::detail::parse_value<R>(booleans, "[false,true]").is_ok());
  EXPECT_EQ(booleans.value(), (std::vector<bool>{false, true}));
}

TEST(CollectMatching, JsonArraysAndNestedEffects) {
  json_cases<json::SimpleReader>();
  json_cases<json::FastReader<>>();
}

template <class R, class Candidate>
void objects(std::string_view input, bool match) {
  Choices<Candidate, PlainObject> value;
  const auto error = hosq::detail::parse_value<R>(value, input);
  ASSERT_TRUE(error.is_ok()) << error.detail;
  if (match) {
    EXPECT_EQ(std::get<0>(value->at(0)).size(), 2U);
    EXPECT_EQ(std::get<0>(value->at(0)).entries().at(0).second, 1);
  } else {
    EXPECT_EQ(std::get<1>(value->at(0)).size(), 2U);
    EXPECT_EQ(std::get<1>(value->at(0)).entries().at(0).second, 1);
    EXPECT_EQ(std::get<1>(value->at(0)).entries().at(1).second, 2);
  }
}

template <class R>
void object_cases() {
  SCOPED_TRACE(
      (std::same_as<R, json::SimpleReader> ? "SimpleReader" : "FastReader"));
  objects<R, Object>(R"([{"a":1,"b":1}])", true);
  objects<R, Object>(R"([{"a":1,"b":2}])", false);
  objects<R, FixedObject>(R"([{"a":1,"a":1}])", true);
  objects<R, FixedObject>(R"([{"a":1,"b":2}])", false);
  objects<R, BothObject>(R"([{"a":1,"a":1}])", true);
  objects<R, BothObject>(R"([{"a":1,"a":2}])", false);
  for (const auto input : {"[{\"a\":1}]", R"([{"a":1,"a":1,"a":1}])"}) {
    Choices<FixedObject, PlainObject> value;
    ASSERT_TRUE(hosq::detail::parse_value<R>(value, input).is_ok());
    EXPECT_EQ(value->at(0).index(), 1U);
  }
  using EmptyObject =
      Value<scan::object | decode::detail::collect<key_a, one, 0>>;
  Choices<EmptyObject, PlainObject> empty;
  EXPECT_TRUE(hosq::detail::parse_value<R>(empty, "[{}]").is_ok());
  ASSERT_TRUE(hosq::detail::parse_value<R>(empty, "[{\"a\":1}]").is_ok());
  EXPECT_EQ(empty->at(0).index(), 1U);
}

TEST(CollectMatching, JsonObjectsMatchKeysValuesAndBoth) {
  object_cases<json::SimpleReader>();
  object_cases<json::FastReader<>>();
}

TEST(CollectMatching, ObjectCollectWritesOrderedDuplicateEntries) {
  constexpr std::string_view input = R"({"b":1,"a":2,"b":3})";
  auto check = [&]<class E>() -> void {
    E object;
    ASSERT_TRUE(
        hosq::detail::parse_value<json::FastReader<>>(object, input).is_ok());
    std::string output;
    json::CompactWriter<> writer(output);
    ASSERT_FALSE(dump(object, writer));
    EXPECT_EQ(output, input);
  };
  check.template operator()<PlainObject>();
  check.template
  operator()<Value<scan::object | decode::detail::collect<key, integer, 3>>>();
}

TEST(FixedObjectCollect, DirectAndStagedAssignmentAgreeOnErrorsAndStorage) {
  constexpr auto collect =
      scan::object | decode::detail::collect<key, integer, 2>;
  using Direct = Value<collect>;
  using Staged = Value<collect | validate::identity>;
  for (std::string_view input :
       {R"({"a":1,"a":2})", "{}", R"({"a":1})", R"({"a":1,"b":2,"c":3})",
        R"({"a":1,"b":false})", R"({"a":1,"b":)", "[]", R"({"a":1,"b":2} {})"}) {
    SCOPED_TRACE(input);
    Direct direct;
    Staged staged;
    direct->entries() = {{{"old-a", 5}, {"old-b", 6}}};
    staged->entries() = direct->entries();
    const auto a = hosq::detail::parse_value<json::SimpleReader>(direct, input);
    const auto b = hosq::detail::parse_value<json::SimpleReader>(staged, input);
    EXPECT_EQ(a.code, b.code);
    EXPECT_EQ(a.offset, b.offset);
    EXPECT_EQ(a.detail, b.detail);
    EXPECT_EQ(direct->entries(), staged->entries());
  }
  Value<scan::object | decode::detail::collect<key, integer, 0>> empty;
  EXPECT_TRUE(
      hosq::detail::parse_value<json::FastReader<>>(empty, "{}").is_ok());
  EXPECT_EQ(
      hosq::detail::parse_value<json::FastReader<>>(empty, R"({"x":0})").code,
      ErrorCode::invalid_length);
}

TEST(FixedObjectCollect, CustomValueObservesTheOriginalDestination) {
  static const int* original = nullptr;
  constexpr auto add_original =
      action<int, int, [](int n) -> int { return n + *original; }>;
  Value<scan::object | decode::detail::collect<key, integer | add_original, 2>>
      doc;
  doc->entries().front().second = 7;
  original = &doc->entries().front().second;
  ASSERT_TRUE(
      hosq::detail::parse_value<json::FastReader<>>(doc, R"({"a":1,"b":2})")
          .is_ok());
  EXPECT_EQ(doc->entries().front().second, 8);
  EXPECT_EQ(doc->entries().back().second, 9);
  original = nullptr;
}

TEST(FixedObjectCollect, DestinationCanOwnTheInputDuringCollection) {
  constexpr auto owned = scan::scalar | cursor_test::text;
  Value<scan::object | decode::detail::collect<owned, integer, 2>> doc;
  auto& source = doc->entries().front().first;
  source = R"({"first member":12345,"second member":67890})";
  // Use a cursor decode: the input lifetime ends at the final assignment.
  ASSERT_TRUE(hosq::detail::decode_into<json::SimpleReader>(
                  doc, std::string_view(source))
                  .is_ok());
  EXPECT_EQ(doc->entries().front(),
            (std::pair<std::string, int>{"first member", 12345}));
  EXPECT_EQ(doc->entries().back(),
            (std::pair<std::string, int>{"second member", 67890}));
}

template <class R, class W>
void roundtrip() {
  struct Input {
    Entry<Key<"items">, Plain> items;
  } input;

  struct Output {
    Field<"items", types::Variant<Dynamic, Plain>> items;
  };

  for (const auto& values : {std::vector<int>{1, 1}, std::vector<int>{1, 2}}) {
    *input.items = values;
    std::string encoded;
    W writer(encoded);
    ASSERT_FALSE(dump(input, writer));
    Output output;
    ASSERT_TRUE(hosq::detail::parse_value<R>(output, encoded).is_ok());
    if (values.at(1) == 1)
      EXPECT_EQ(std::get<0>(*output.items), values);
    else
      EXPECT_EQ(std::get<1>(*output.items), values);
  }
}

TEST(CollectMatching, ObjectRootRoundtripsAcrossFormats) {
  roundtrip<json::SimpleReader, json::CompactWriter<>>();
  roundtrip<json::FastReader<>, json::CompactWriter<>>();
  roundtrip<msgpack::Reader<>, msgpack::Writer<>>();
  roundtrip<bson::Reader<>, bson::Writer<>>();
  roundtrip<toml::Reader<>, toml::Writer<>>();
}

}  // namespace
