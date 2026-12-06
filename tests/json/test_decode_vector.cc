#include <gtest/gtest.h>

#include <hosq/hosq.hh>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "hosq/field.hh"
#include "hosq/format/json/simple_reader.hh"
#include "reader_test_types.hh"

using namespace std::string_view_literals;
using namespace hosq;

namespace {

using IntArrayValue =
    Elem<scan::array | decode::collect<scan::scalar | decode::number<int>> |
             store::assign,
         noop_encoder>;

using IntArrayEachValue =
    Elem<scan::array | decode::each<scan::scalar | decode::number_into<int>>,
         noop_encoder>;

using NumberObjectValue =
    Elem<scan::object |
             decode::collect<scan::scalar | decode::string_view,
                             scan::scalar | decode::number<int>> |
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

inline constexpr auto even_push =
    match::predicate<EvenPushImpl{}> | store::assign;

template <class Reader, auto Pipeline, class Storage>
auto invoke_pipeline(std::string_view input, Storage& storage) {
  auto reader = Reader{};
  auto state = typename Reader::state_type{};
  reader.reset(state, input);
  (void)reader.next_token(state);
  auto ctx =
      DecodeContext<Storage, Reader, TryPhase::normal>{storage, reader, state};
  return std::remove_cvref_t<decltype(Pipeline)>::invoke(ctx);
}

template <class Reader, auto Pipeline>
auto invoke_pipeline(std::string_view input) {
  auto reader = Reader{};
  auto state = typename Reader::state_type{};
  reader.reset(state, input);
  (void)reader.next_token(state);
  auto scratch = int{};
  auto storage_ctx =
      DecodeContext<int, Reader, TryPhase::normal>{scratch, reader, state};
  auto ctx = DecodeContext<void, Reader, TryPhase::normal>{storage_ctx};
  return std::remove_cvref_t<decltype(Pipeline)>::invoke(ctx);
}

template <StringLiteral Name>
using FieldKey = Elem<scan::scalar | decode::string_view | match::literal<Name>,
                      noop_encoder>;

struct Document {
  Try<Entry<FieldKey<"ids">, IntArrayValue>> ids;
};

}  // namespace

template <class Reader>
class DecodeVectorTest : public test::RuntimeReaderTest<Reader> {};

TYPED_TEST_SUITE(DecodeVectorTest, test::RuntimeReaderTypes);

TYPED_TEST(DecodeVectorTest, CollectsTopLevelArrayValues) {
  auto ids = IntArrayValue{};

  const auto result = decode_into<TypeParam>(ids, "[1,2,3]"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_EQ(ids.value().size(), 3U);
  EXPECT_EQ(ids.value()[0], 1);
  EXPECT_EQ(ids.value()[1], 2);
  EXPECT_EQ(ids.value()[2], 3);
}

TYPED_TEST(DecodeVectorTest, EachStoresTopLevelArrayValues) {
  auto ids = IntArrayEachValue{};

  const auto result = decode_into<TypeParam>(ids, "[4,5,6]"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_EQ(ids.value().size(), 3U);
  EXPECT_EQ(ids.value()[0], 4);
  EXPECT_EQ(ids.value()[1], 5);
  EXPECT_EQ(ids.value()[2], 6);
}

TYPED_TEST(DecodeVectorTest, DecodesObjectMemberArrayValues) {
  auto document = Document{};

  const auto result = decode_into<TypeParam>(document, R"({"ids":[4,5]})"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_EQ(document.ids->size(), 2U);
  EXPECT_EQ((*document.ids)[0], 4);
  EXPECT_EQ((*document.ids)[1], 5);
}

TYPED_TEST(DecodeVectorTest, DecodesObjectMemberArrayValuesWithReorderedKeys) {
  struct WithArrayAndScalar {
    Try<Entry<FieldKey<"ids">, IntArrayValue>> ids;
    Try<Entry<
        FieldKey<"version">,
        Elem<scan::scalar | decode::number<int> | store::assign, noop_encoder>>>
        version;
  };

  auto document = WithArrayAndScalar{};

  const auto result =
      decode_into<TypeParam>(document, R"({"version":2,"ids":[7,8]})"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(*document.version, 2);
  ASSERT_EQ(document.ids->size(), 2U);
  EXPECT_EQ((*document.ids)[0], 7);
  EXPECT_EQ((*document.ids)[1], 8);
}

TYPED_TEST(DecodeVectorTest, RequiresArrayBegin) {
  auto ids = IntArrayValue{};

  const auto result = decode_into<TypeParam>(ids, "1"sv);

  ASSERT_FALSE(result.is_ok());
  EXPECT_EQ(result.code, ErrorCode::type_mismatch);
  EXPECT_EQ(result.detail, "scan::array expected array"sv);
}

TYPED_TEST(DecodeVectorTest, RejectsInvalidElement) {
  auto ids = IntArrayValue{};

  const auto result = decode_into<TypeParam>(ids, R"([1,"x"])"sv);

  ASSERT_FALSE(result.is_ok());
  EXPECT_EQ(result.code, ErrorCode::invalid_number);
  EXPECT_EQ(result.detail, "decode::number could not consume scalar token"sv);
}

TYPED_TEST(DecodeVectorTest, CollectsEmptyArrayValues) {
  auto ids = IntArrayValue{};

  const auto result = decode_into<TypeParam>(ids, "[]"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_TRUE(ids.value().empty());
}

TYPED_TEST(DecodeVectorTest, EachAggregatesMatchResultsAcrossElements) {
  constexpr auto pipeline =
      scan::array | decode::each<scan::scalar | decode::number<int> | even_push>;

  auto values = std::vector<int>{};
  const auto result =
      invoke_pipeline<TypeParam, pipeline>("[2,4,5,8]"sv, values);

  static_assert(
      std::same_as<std::remove_cvref_t<decltype(result)>, MatchResult<void>>);
  EXPECT_FALSE(result.matched());
  EXPECT_TRUE(values.empty());
}

TYPED_TEST(DecodeVectorTest, EachMatchesEmptyArray) {
  constexpr auto pipeline =
      scan::array | decode::each<scan::scalar | decode::number<int> | even_push>;

  auto values = std::vector<int>{};
  const auto result = invoke_pipeline<TypeParam, pipeline>("[]"sv, values);

  EXPECT_TRUE(result.matched());
  EXPECT_TRUE(values.empty());
}

TYPED_TEST(DecodeVectorTest, CollectCanReturnBoolValues) {
  constexpr auto pipeline =
      scan::array |
      decode::collect<scan::scalar | decode::number<int> |
                      decode::custom<[](int value) constexpr -> bool {
                        return value % 2 == 0;
                      }>>;

  const auto result = invoke_pipeline<TypeParam, pipeline>("[2,3,4]"sv);

  ASSERT_EQ(result.size(), 3U);
  EXPECT_TRUE(result[0]);
  EXPECT_FALSE(result[1]);
  EXPECT_TRUE(result[2]);
}

TYPED_TEST(DecodeVectorTest, CollectsKeysAndValues) {
  auto object = NumberObjectValue{};

  const auto result = decode_into<TypeParam>(object, R"({"x":1,"y":2,"z":3})"sv);

  ASSERT_TRUE(result.is_ok());
  ASSERT_EQ(object.value().keys().size(), 3U);
  ASSERT_EQ(object.value().values().size(), 3U);
  EXPECT_EQ(object.value().keys()[0], "x"sv);
  EXPECT_EQ(object.value().keys()[1], "y"sv);
  EXPECT_EQ(object.value().keys()[2], "z"sv);
  EXPECT_EQ(object.value().values()[0], 1);
  EXPECT_EQ(object.value().values()[1], 2);
  EXPECT_EQ(object.value().values()[2], 3);
}

TYPED_TEST(DecodeVectorTest, CollectsEmptyObject) {
  auto object = NumberObjectValue{};

  const auto result = decode_into<TypeParam>(object, "{}"sv);

  ASSERT_TRUE(result.is_ok());
  EXPECT_TRUE(object.value().keys().empty());
  EXPECT_TRUE(object.value().values().empty());
}

TYPED_TEST(DecodeVectorTest, AggregatesMatchResultsAcrossMembers) {
  constexpr auto pipeline =
      scan::object |
      decode::each<scan::scalar | decode::string_view | store::assign,
                   scan::scalar | decode::number<int> |
                       match::predicate<[](int value) constexpr -> bool {
                         return value > 0;
                       }>>;

  auto object_state =
      Map<std::vector<std::string_view>, std::vector<detail::NoStorage>>{};
  const auto result = invoke_pipeline<TypeParam, pipeline>(
      R"({"x":1,"y":-2,"z":3})"sv, object_state);

  EXPECT_FALSE(result.matched());
  EXPECT_TRUE(object_state.keys().empty());
  EXPECT_TRUE(object_state.values().empty());
}

TEST(FastJsonTypedVector, DecodesAcrossInlinePrefixAndGrowthBoundaries) {
  struct Document {
    Try<hosq::Field<"ids", types::Array<types::Int32>>> ids;
    Try<hosq::Field<"version", types::Int32>> version;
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
    Document compact;
    ASSERT_TRUE(decode_document_into<json::FastReader<>>(compact, raw).is_ok());
    EXPECT_EQ(*compact.version, 2);
    EXPECT_EQ(*compact.ids, expected);
    if (size == 0) continue;
    fallback += ",2147483648]}";
    Document fast_error;
    Document simple_error;
    const auto actual =
        decode_document_into<json::FastReader<>>(fast_error, fallback);
    const auto reference =
        decode_document_into<json::SimpleReader>(simple_error, fallback);
    EXPECT_FALSE(actual.is_ok());
    EXPECT_EQ(actual.code, reference.code);
    EXPECT_EQ(actual.offset, reference.offset);
    EXPECT_EQ(actual.path, reference.path);
    EXPECT_EQ(*fast_error.ids, *simple_error.ids);
  }
}
