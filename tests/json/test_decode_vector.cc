#include <gtest/gtest.h>

#include <hosq/hosq.hh>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../support/cursor_values.hh"
#include "../support/json_tokens.hh"
#include "hosq/field.hh"
#include "hosq/format/json/reader.hh"

using namespace std::string_view_literals;
using namespace hosq;

namespace {

using IntArrayValue =
    Elem<scan::array | decode::detail::collect<scan::scalar | decode::detail::number<int>> |
             store::assign,
         noop_encoder>;

using IntArrayEachValue =
    Elem<scan::array |
             decode::detail::each<scan::scalar | decode::detail::number<int> | store::assign>,
         noop_encoder>;

using NumberObjectValue =
    Elem<scan::object |
             decode::detail::collect<scan::scalar | decode::string_view,
                                     scan::scalar | decode::detail::number<int>> |
             store::assign,
         noop_encoder>;

struct EvenPushImpl {
  template <class Input, class Context>
  auto operator()(Input value, Context& ctx) const -> bool {
    const auto is_even = value % 2 == 0;
    ctx.value() = std::move(value);
    return is_even;
  }
};

inline constexpr auto even_push = match::predicate<EvenPushImpl{}> | store::assign;

template <class Reader, auto Pipeline, class Storage>
auto invoke_pipeline(std::string_view input, Storage& storage) {
  auto reader = Reader{};
  auto state = typename Reader::state_type{};
  reader.reset(state, input);
  (void)reader.next_token(state);
  auto ctx = DecodeContext<Storage, Reader, TryPhase::normal>{storage, reader, state};
  return std::remove_cvref_t<decltype(Pipeline)>::invoke(ctx);
}

template <class Reader, auto Pipeline>
auto invoke_pipeline(std::string_view input) {
  auto reader = Reader{};
  auto state = typename Reader::state_type{};
  reader.reset(state, input);
  (void)reader.next_token(state);
  auto scratch = int{};
  auto storage_ctx = DecodeContext<int, Reader, TryPhase::normal>{scratch, reader, state};
  auto ctx = DecodeContext<void, Reader, TryPhase::normal>{storage_ctx};
  return std::remove_cvref_t<decltype(Pipeline)>::invoke(ctx);
}

struct VectorDocument {
  Entry<Key<"ids">, IntArrayValue> ids;
};

}  // namespace

TEST(DecodeVectorTest, CollectsTopLevelArrayValues) {
  auto ids = IntArrayValue{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(ids, "[1,2,3]"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_EQ(ids.value().size(), 3U);
  EXPECT_EQ(ids.value()[0], 1);
  EXPECT_EQ(ids.value()[1], 2);
  EXPECT_EQ(ids.value()[2], 3);
}

TEST(DecodeVectorTest, EachStoresTopLevelArrayValues) {
  auto ids = IntArrayEachValue{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(ids, "[4,5,6]"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_EQ(ids.value().size(), 3U);
  EXPECT_EQ(ids.value()[0], 4);
  EXPECT_EQ(ids.value()[1], 5);
  EXPECT_EQ(ids.value()[2], 6);
}

TEST(DecodeVectorTest, DecodesObjectMemberArrayValues) {
  auto document = VectorDocument{};

  const auto result =
      hosq::detail::decode_into<hosq::json::Reader<>>(document, R"({"ids":[4,5]})"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_EQ(document.ids->size(), 2U);
  EXPECT_EQ((*document.ids)[0], 4);
  EXPECT_EQ((*document.ids)[1], 5);
}

TEST(DecodeVectorTest, DecodesObjectMemberArrayValuesWithReorderedKeys) {
  struct WithArrayAndScalar {
    Entry<Key<"ids">, IntArrayValue> ids;
    Entry<Key<"version">,
          Elem<scan::scalar | decode::detail::number<int> | store::assign, noop_encoder>>
        version;
  };

  auto document = WithArrayAndScalar{};

  const auto result =
      hosq::detail::decode_into<hosq::json::Reader<>>(document, R"({"version":2,"ids":[7,8]})"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(*document.version, 2);
  ASSERT_EQ(document.ids->size(), 2U);
  EXPECT_EQ((*document.ids)[0], 7);
  EXPECT_EQ((*document.ids)[1], 8);
}

TEST(DecodeVectorTest, RequiresArrayBegin) {
  auto ids = IntArrayValue{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(ids, "1"sv);

  ASSERT_FALSE(result.is_ok());
  EXPECT_EQ(result.code, ErrorCode::type_mismatch);
  EXPECT_EQ(result.detail, "scan::array expected array"sv);
}

TEST(DecodeVectorTest, RejectsInvalidElement) {
  auto ids = IntArrayValue{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(ids, R"([1,"x"])"sv);

  ASSERT_FALSE(result.is_ok());
  EXPECT_EQ(result.code, ErrorCode::invalid_number);
  EXPECT_EQ(result.detail, "decode::number could not consume scalar token"sv);
}

TEST(DecodeVectorTest, CollectsEmptyArrayValues) {
  auto ids = IntArrayValue{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(ids, "[]"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_TRUE(ids.value().empty());
}

TEST(DecodeVectorTest, EachAggregatesMatchResultsAcrossElements) {
  constexpr auto pipeline =
      scan::array | decode::detail::each<scan::scalar | decode::detail::number<int> | even_push>;

  auto values = std::vector<int>{};
  const auto result = invoke_pipeline<hosq::json::Reader<>, pipeline>("[2,4,5,8]"sv, values);

  static_assert(std::same_as<std::remove_cvref_t<decltype(result)>, MatchResult<void>>);
  EXPECT_FALSE(result.matched());
  EXPECT_TRUE(values.empty());
}

TEST(DecodeVectorTest, EachMatchesEmptyArray) {
  constexpr auto pipeline =
      scan::array | decode::detail::each<scan::scalar | decode::detail::number<int> | even_push>;

  auto values = std::vector<int>{};
  const auto result = invoke_pipeline<hosq::json::Reader<>, pipeline>("[]"sv, values);

  EXPECT_TRUE(result.matched());
  EXPECT_TRUE(values.empty());
}

TEST(DecodeVectorTest, CollectCanReturnBoolValues) {
  constexpr auto pipeline =
      scan::array | decode::detail::collect<
                        scan::scalar | decode::detail::number<int> |
                        decode::custom<[](int value) constexpr -> bool { return value % 2 == 0; }>>;

  const auto result = invoke_pipeline<hosq::json::Reader<>, pipeline>("[2,3,4]"sv);

  ASSERT_EQ(result.size(), 3U);
  EXPECT_TRUE(result[0]);
  EXPECT_FALSE(result[1]);
  EXPECT_TRUE(result[2]);
}

TEST(DecodeVectorTest, CollectsKeysAndValues) {
  auto object = NumberObjectValue{};

  const auto result =
      hosq::detail::decode_into<hosq::json::Reader<>>(object, R"({"x":1,"y":2,"z":3})"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(object.value().entries(),
            (std::vector<std::pair<std::string_view, int>>{{"x", 1}, {"y", 2}, {"z", 3}}));
}

TEST(DecodeVectorTest, CollectsEmptyObject) {
  auto object = NumberObjectValue{};

  const auto result = hosq::detail::decode_into<hosq::json::Reader<>>(object, "{}"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_TRUE(object.value().empty());
}

TEST(DecodeVectorTest, AggregatesMatchResultsAcrossMembers) {
  constexpr auto pipeline =
      scan::object |
      decode::detail::each<
          scan::scalar | decode::string_view | store::assign,
          scan::scalar | decode::detail::number<int> |
              match::predicate<[](int value) constexpr -> bool { return value > 0; }>>;

  auto object_state = Map<std::vector<std::string_view>, std::vector<detail::NoStorage>>{};
  const auto result =
      invoke_pipeline<hosq::json::Reader<>, pipeline>(R"({"x":1,"y":-2,"z":3})"sv, object_state);

  EXPECT_FALSE(result.matched());
  EXPECT_TRUE(object_state.keys().empty());
  EXPECT_TRUE(object_state.values().empty());
}

TEST(FastJsonTypedVector, DecodesAcrossInlinePrefixAndGrowthBoundaries) {
  struct VectorDocument {
    hosq::Field<"ids", cursor_test::List<types::Int32>> ids;
    hosq::Field<"version", types::Int32> version;
  };

  for (const int size : {0, 1, 31, 32, 33, 63, 64, 65, 130}) {
    SCOPED_TRACE(size);
    std::string raw = R"({"version":2,"ids":[)";
    std::vector<int> expected;
    for (int i = 0; i < size; ++i) {
      if (i != 0) raw += ',';
      expected.push_back(i - 33);
      raw += std::to_string(expected.back());
    }
    auto fallback = raw;
    raw += "]}";
    VectorDocument compact;
    ASSERT_TRUE(hosq::detail::parse_value<json::FastReader<>>(compact, raw).is_ok());
    EXPECT_EQ(*compact.version, 2);
    EXPECT_EQ(*compact.ids, expected);
    if (size == 0) continue;
    fallback += ",2147483648]}";
    VectorDocument fast_error;
    VectorDocument reference_error;
    const auto actual = hosq::detail::parse_value<json::FastReader<>>(fast_error, fallback);
    const auto reference =
        hosq::detail::parse_value<hosq::test::JsonTokens>(reference_error, fallback);
    EXPECT_FALSE(actual.is_ok());
    EXPECT_EQ(actual.code, reference.code);
    EXPECT_EQ(actual.offset, reference.offset);
    EXPECT_EQ(actual.path, reference.path);
    EXPECT_EQ(*fast_error.ids, *reference_error.ids);
  }
}
