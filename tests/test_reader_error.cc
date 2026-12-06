#include <gtest/gtest.h>

#include <type_traits>

#include "hosq/format/json/reader.hh"

namespace {

using namespace hosq;

static_assert(sizeof(detail::ErrorState) == sizeof(ErrorCode));
static_assert(std::is_trivially_copyable_v<detail::ErrorState>);
static_assert(std::is_trivially_copyable_v<detail::ErrorInfo>);
static_assert(Error{}.has_error());
static_assert(detail::ErrorState{}.has_error());
static_assert(detail::ErrorInfo{}.has_error());
static_assert(detail::ErrorState::ok().is_ok());
static_assert(!detail::ErrorState::ok().has_error());
static_assert(!static_cast<bool>(detail::ErrorState::ok()));
static_assert(detail::ErrorState{ErrorCode::out_of_range}.has_error());
static_assert(detail::ErrorState{ErrorCode::out_of_range}.kind() ==
              kind_of(ErrorCode::out_of_range));

TEST(ReaderError, FastReaderClearsRawFailureAfterCheckpointRecovery) {
  auto check = [](auto advance) -> auto {
    json::FastReader<> reader;
    json::FastReader<>::state_type state;
    reader.reset(state, "[1,]");
    ASSERT_TRUE(reader.next_token(state));
    const auto checkpoint = state.checkpoint();
    ASSERT_TRUE(advance(reader, state));
    ASSERT_FALSE(advance(reader, state));
    ASSERT_EQ(reader.error(state).code, ErrorCode::unexpected_token);
    EXPECT_NE(reader.error(state).offset, 0U);
    EXPECT_FALSE(reader.error(state).detail.empty());

    state.rollback(checkpoint);
    ASSERT_TRUE(advance(reader, state));
    const auto error = reader.error(state);
    EXPECT_TRUE(error.is_ok());
    EXPECT_EQ(error.offset, 0U);
    EXPECT_TRUE(error.detail.empty());
    EXPECT_EQ(reader.current_token(state).type, TokenType::Scalar);
  };
  check([](auto& reader, auto& state) -> auto {
    return reader.next_token(state);
  });
  check([](auto& reader, auto& state) -> auto {
    return next_token<Expect::next_element_or_end>(reader, state);
  });
}

}  // namespace
