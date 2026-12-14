#include <gtest/gtest.h>

#include <concepts>
#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/reader_option.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;
using namespace hosq::json;

constexpr auto checks = enable<check_duplication> | disable<jit>;
using Strict = json::Reader<checks>;
static_assert(
    std::same_as<Strict, json::Reader<ReaderOptions{
                             .jit = false, .check_duplication = true}>>);
static_assert(
    std::same_as<json::Reader<checks | enable<jit> | disable<check_duplication>>,
                 json::Reader<>>);
static_assert(std::same_as<json::Reader<ReaderOptions{.max_depth = 64} | checks>,
                           json::Reader<checks | max_depth<64>>>);
static_assert(std::same_as<
              json::Reader<max_depth<12> | padding<InputPadding::zero_padded_8> |
                           whitespace<WhitespaceMode::Pretty> |
                           frames<FrameStorage::fixed>>,
              ZeroAllocReader<12, InputPadding::zero_padded_8,
                              WhitespaceMode::Pretty>>);
static_assert(std::same_as<json::Reader<12>, FastReader<12>>);
static_assert(
    std::same_as<json::Writer<disable<jit> | max_depth<12>>,
                 json::Writer<WriterOptions{.jit = false, .max_depth = 12}>>);
static_assert(std::same_as<json::Writer<12>, CompactWriter<12>>);
static_assert(!Strict::options.jit && json::Writer<>::options.jit);

struct Row {
  Field<"id", Elem<scan::scalar | decode::detail::number<int> | store::assign,
                   noop_encoder>>
      id;
  Field<"ignored", Elem<decode::skip, noop_encoder>> ignored;
};

TEST(JsonReaderOption, TypedSkipChecksDecodedKeysInEachObject) {
  Row row;
  constexpr std::string_view good =
      R"({"\u0069d":7,"ignored":[{"id":1},{"id":2}]})";
  ASSERT_FALSE(hosq::detail::decode_into<Strict>(row, good));
  EXPECT_EQ(*row.id, 7);
  constexpr std::string_view bad = R"({"id":7,"ignored":[{"x":1,"\u0078":2}]})";
  Row plain;
  ASSERT_FALSE(hosq::detail::decode_into<json::Reader<>>(plain, bad));
  Row checked;
  auto err = hosq::detail::decode_into<Strict>(checked, bad);
  EXPECT_EQ(err.code, ErrorCode::duplicate_member);
  EXPECT_EQ(err.offset, bad.find(R"(\u0078)"));
  EXPECT_FALSE(err.path.empty());
}

TEST(JsonReaderOption, TruncatedStringPreservesDomDiagnostics) {
  const std::string_view wire = R"({"meta":{"id":"unfinished})";
  Dom doc;
  const auto expected = hosq::detail::parse_value<json::Reader<>>(doc, wire);
  const auto actual = hosq::detail::parse_value<Strict>(doc, wire);
  ASSERT_EQ(expected.code, ErrorCode::unexpected_eof);
  EXPECT_EQ(actual.code, expected.code);
  EXPECT_EQ(actual.detail, expected.detail);
  EXPECT_EQ(actual.offset, expected.offset);
  EXPECT_EQ(actual.path, expected.path);
}

TEST(JsonReaderOption, ChecksReservedDocumentsAndDepthLimits) {
  Dom doc{128};
  ASSERT_FALSE(hosq::detail::parse_value<Strict>(doc, R"({"id":1})"));
  if constexpr (hosq::detail::use_fast_paths)
    EXPECT_EQ(doc.node_capacity(), 128u);
  using Shallow = json::Reader<checks | max_depth<2>>;
  EXPECT_TRUE(hosq::detail::parse_value<Shallow>(doc, "[[[0]]]"));
  EXPECT_EQ(doc.view()["id"], 1);
  ASSERT_FALSE(hosq::detail::parse_value<Shallow>(doc, "[[0]]"));
}

TEST(JsonReaderOption, RestoresKeysOnRollbackAndReset) {
  Strict reader;
  Strict::state_type state;
  constexpr std::string_view wire = R"({"x":1,"y":2,"x":3})";
  for (int i = 0; i < 2; ++i) {
    reader.reset(state, wire);
    for (int n = 0; n < 3; ++n) ASSERT_TRUE(reader.next_token(state));
    auto saved = state.checkpoint();
    ASSERT_TRUE(reader.next_token(state));
    state.rollback(saved);
    ASSERT_TRUE(reader.next_token(state));
    ASSERT_TRUE(reader.next_token(state));
    EXPECT_FALSE(reader.next_token(state));
    EXPECT_EQ(reader.error(state).code, ErrorCode::duplicate_member);
  }
}

TEST(JsonReaderOption, OneDocumentAcceptsIndependentReadersAndWriters) {
  std::string input = R"({"a":1,"\u0061":2})";
  Dom doc;
  ASSERT_FALSE(hosq::detail::parse_value<json::Reader<>>(doc, input));
  for (bool borrow : {true, false}) {
    const auto err = borrow ? hosq::detail::parse_value<Strict>(
                                  doc, input.data(), input.size())
                            : hosq::detail::parse_value<Strict>(doc, input);
    ASSERT_EQ(err.code, ErrorCode::duplicate_member);
    EXPECT_EQ(err.offset, 8u);
    EXPECT_EQ(doc.size(), 2u);
  }
  std::string output;
  ASSERT_FALSE(dump<json::Writer<disable<jit>>>(doc, output));
  EXPECT_EQ(output, R"({"a":1,"a":2})");
}

}  // namespace
