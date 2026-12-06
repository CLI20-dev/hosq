#include <gtest/gtest.h>

#include <hosq/format/json/reader.hh>
#include <hosq/hosq.hh>
#include <string>

using namespace hosq;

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
