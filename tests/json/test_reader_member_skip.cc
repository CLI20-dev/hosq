#include <gtest/gtest.h>

#include <hosq/format/json/reader.hh>
#include <hosq/hosq.hh>
#include <string>

namespace member_skip_test {

using Reader = hosq::json::FastReader<17, hosq::json::InputPadding::none,
                                      hosq::json::WhitespaceMode::Compact>;
auto value_calls() -> int& {
  static int count = 0;
  return count;
}

}  // namespace member_skip_test

namespace hosq::ext {

template <>
struct DecodeSkipValue<member_skip_test::Reader> {
  template <class T, TryPhase P>
  void operator()(const ScalarView&,
                  DecodeContext<T, member_skip_test::Reader, P>&) const {}

  template <class T, TryPhase P>
  void operator()(DecodeContext<T, member_skip_test::Reader, P>& ctx) const {
    ++member_skip_test::value_calls();
    if constexpr (P == TryPhase::normal) {
      if (!ctx.reader().next_token(ctx.reader_state())) return;
    }
    (void)ctx.reader().resolve_skip(ctx.reader_state());
  }
};

}  // namespace hosq::ext

namespace {

using namespace hosq;
using Number =
    Elem<scan::scalar | decode::number<int> | store::assign, noop_encoder>;
using SkipKey = Elem<scan::scalar | decode::skip, noop_encoder>;
using SkipValue = Elem<decode::skip, noop_encoder>;

struct Fields {
  Try<Entry<Key<"id">, Number>> id;
  Try<Entry<SkipKey, SkipValue>> skip;
};

struct ObserveKey {
  static inline int calls = 0;

  template <class C>
  void operator()(const ScalarView&, const C&) const {
    ++calls;
  }
};

struct ObservedFields {
  Try<Entry<Key<"id">, Number>> id;
  Try<Entry<Elem<scan::scalar | step<ObserveKey> |
                     match::predicate<[]() -> auto { return true; }>,
                 noop_encoder>,
            SkipValue>>
      skip;
};

template <json::InputPadding P, json::WhitespaceMode M>
void examples() {
  using R = json::FastReader<128, P, M>;
  for (std::string input :
       {R"({"id":1,"a":0,"b":true,"c":"escaped\"text","id":7,"z":null})",
        R"({"a":1,"b":null,"id":7})",
        R"({"a":[1,{"b":2}],"x":false,"id":7,"tail":{}})",
        R"({"a":trueX,"b":1.2.3e+-,"id":7})",
        "{\n    \"a\" : 1,\t\"b\":\"x\\\\y\",\r\n    \"id\":7\n}"}) {
    const auto size = input.size();
    input.append(8, '\0');
    Fields f;
    EXPECT_TRUE(decode_into<R>(f, {input.data(), size}).is_ok());
    EXPECT_EQ(*f.id, 7);
  }
}

}  // namespace

TEST(ReaderMemberSkip, ScalarsContainersDuplicatesAndWhitespace) {
  examples<json::InputPadding::none, json::WhitespaceMode::Auto>();
  examples<json::InputPadding::none, json::WhitespaceMode::Pretty>();
  examples<json::InputPadding::none, json::WhitespaceMode::Compact>();
  examples<json::InputPadding::zero_padded_4, json::WhitespaceMode::Auto>();
  examples<json::InputPadding::zero_padded_4, json::WhitespaceMode::Pretty>();
  examples<json::InputPadding::zero_padded_4, json::WhitespaceMode::Compact>();
  examples<json::InputPadding::zero_padded_8, json::WhitespaceMode::Auto>();
  examples<json::InputPadding::zero_padded_8, json::WhitespaceMode::Pretty>();
  examples<json::InputPadding::zero_padded_8, json::WhitespaceMode::Compact>();
}

TEST(ReaderMemberSkip, CustomFallbackStillObservesEveryUnknownMember) {
  ObservedFields f;
  ObserveKey::calls = 0;
  EXPECT_TRUE(decode_into<json::FastReader<>>(
                  f, R"({"a":1,"b":true,"id":7,"c":null,"d":"text"})")
                  .is_ok());
  EXPECT_EQ(ObserveKey::calls, 4);
  EXPECT_EQ(*f.id, 7);
}

TEST(ReaderMemberSkip, KnownKeyHandlerIsReachedWithoutIntermediateScalarTokens) {
  using R = json::FastReader<>;
  R reader;
  R::state_type state;
  reader.reset(state, R"({"a":1,"b":true,"id":7})");
  ASSERT_TRUE(reader.next_token(state));
  ASSERT_TRUE(next_token<Expect::next_member_or_end>(reader, state));
  int calls = 0;
  auto handlers = std::tuple{meta::make_handler<"id">([&]() -> auto {
    ++calls;
    EXPECT_EQ(state.current.length, 2u);
    EXPECT_EQ(state.pos - state.begin, 20);
  })};
  auto scan = [&]() -> std::string_view {
    ADD_FAILURE() << "standard skipped keys should not require scan callback";
    return {};
  };
  EXPECT_TRUE(reader.match_const_key(state, handlers, scan, std::true_type{}));
  EXPECT_EQ(calls, 1);
}

TEST(ReaderMemberSkip, CustomSkipAdapterIsNotBypassed) {
  Fields f;
  member_skip_test::value_calls() = 0;
  EXPECT_TRUE(decode_into<member_skip_test::Reader>(
                  f, R"({"a":1,"b":true,"id":7,"c":null,"d":"text"})")
                  .is_ok());
  EXPECT_EQ(member_skip_test::value_calls(), 4);
  EXPECT_EQ(*f.id, 7);
}

TEST(ReaderMemberSkip, OrderedProjectionResumesAfterUnknownAndRepeatedKeys) {
  struct Projection {
    Try<Entry<Key<"first">, Number>> first;
    Try<Entry<Key<"second">, Number>> second;
    Try<Entry<SkipKey, SkipValue>> skip;
  };

  for (std::string_view input :
       {R"({"first":1,"second":2,"first":7})",
        R"({"second":2,"unused":[{"first":9}],"first":7})",
        R"({"first":1,"unused":true,"first":7, "second" : 2})"}) {
    Projection row;
    ASSERT_TRUE(decode_into<json::FastReader<>>(row, input).is_ok()) << input;
    EXPECT_EQ(*row.first, 7);
    EXPECT_EQ(*row.second, 2);
  }
}

TEST(ReaderMemberSkip, OrderedProjectionPreservesValueRejection) {
  using Positive =
      Elem<scan::scalar | decode::number<int> |
               match::predicate<[](int n) -> auto { return n > 0; }> |
               store::assign,
           noop_encoder>;

  struct Projection {
    Try<Entry<Key<"first">, Number>> first;
    Try<Entry<Key<"positive">, Positive>> positive;
    Try<Entry<SkipKey, SkipValue>> skip;
  } row;

  *row.positive = 5;
  ASSERT_TRUE(decode_into<json::FastReader<>>(
                  row, R"({"first":1,"positive":-3,"first":7})")
                  .is_ok());
  EXPECT_EQ(*row.first, 7);
  EXPECT_EQ(*row.positive, 5);
}

TEST(ReaderMemberSkip, OrderedProjectionHonorsNamedFieldOnceStorage) {
  struct Projection {
    Try<hosq::Field<"id", types::Uint64>> id;
    Try<Entry<SkipKey, SkipValue>> skip;
  } row;

  using R = json::FastReader<>;
  auto error = decode_document_into<R>(row, R"({"id":7,"extra":[],"id":8})");
  EXPECT_EQ(error.code, ErrorCode::duplicate_member);
  EXPECT_EQ(*row.id, 7U);
}

TEST(ReaderMemberSkip, UnorderedProjectionSharesPrefixesAndPreservesRejection) {
  using Positive =
      Elem<scan::scalar | decode::number<int> |
               match::predicate<[](int n) -> auto { return n > 0; }> |
               store::assign,
           noop_encoder>;

  struct Projection {
    Try<Entry<Key<"x">, Number>> x;
    Try<Entry<Key<"xy">, Positive>> xy;
    Try<Entry<Key<"">, Number>> empty;
    Try<Entry<SkipKey, SkipValue>> skip;
  } row;

  *row.xy = 4;
  ASSERT_TRUE(decode_into<json::FastReader<>>(
                  row, R"({"":[0],"xyz":{"x":[1]},"xy":-3,"":8,"x":2})")
                  .has_error());
  ASSERT_TRUE(decode_into<json::FastReader<>>(
                  row, R"({"xyz":{"x":[1]},"":8,"xy":-3,"x":2})")
                  .is_ok());
  EXPECT_EQ(*row.x, 2);
  EXPECT_EQ(*row.xy, 4);
  EXPECT_EQ(*row.empty, 8);
}
