#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;
using Fixed = json::ZeroAllocReader<8>;

template <class R>
concept CanBorrowStatic = requires(StaticDom<4>& doc, char* data) {
  hosq::detail::parse_value<R>(doc, data, 4);
};

static_assert(CanBorrowStatic<Fixed>);
static_assert(!CanBorrowStatic<json::Reader<>>);
static_assert(
    !CanBorrowStatic<json::Reader<json::ParseOption().check_duplication(true)>>);
static_assert(!std::is_copy_constructible_v<StaticDom<8>>);
static_assert(!std::is_move_constructible_v<StaticDom<8>>);

TEST(JsonStaticDom, ExactFitAndLazyStrings) {
  auto input =
      std::to_array(R"({"\u006b":["a\nb",18446744073709551615],"k":true})");
  StaticDom<7> doc;
  EXPECT_TRUE(doc.empty());
  ASSERT_FALSE(
      hosq::detail::parse_value<Fixed>(doc, input.data(), input.size() - 1));
  EXPECT_EQ(doc.node_capacity(), 7u);
  EXPECT_EQ(doc.view().size(), 2u);
  EXPECT_EQ(doc.view()["k"][0], "a\nb");
  EXPECT_EQ(doc.view()["k"][1].as<DomKind::Uint64>(), 18446744073709551615ULL);
  std::string out;
  ASSERT_FALSE(dump<json::Writer<>>(doc.view(), out));
  EXPECT_EQ(out, R"({"k":["a\nb",18446744073709551615],"k":true})");
  doc.reset();
  EXPECT_TRUE(doc.view().empty());
}

TEST(JsonStaticDom, CapacityIncludesKeysAndContainers) {
  auto check = []<std::size_t N>(StaticDom<N>& doc, std::string input,
                                 std::size_t offset) -> auto {
    auto error =
        hosq::detail::parse_value<Fixed>(doc, input.data(), input.size());
    EXPECT_EQ(error.code, ErrorCode::output_too_large);
    EXPECT_EQ(error.offset, offset);
    EXPECT_TRUE(error.path.empty());
    EXPECT_TRUE(doc.empty());
  };
  StaticDom<0> none;
  check(none, "0", 0);
  StaticDom<1> one;
  check(one, R"({"k":0})", 2);
  check(one, "[[]]", 1);
  StaticDom<2> two;
  check(two, R"({"k":[]})", 5);
  check(two, "[1,2]", 3);
  auto ok = std::to_array("[0]");
  ASSERT_FALSE(hosq::detail::parse_value<Fixed>(two, ok.data(), ok.size() - 1));
  EXPECT_EQ(two.view()[0], 0);
}

TEST(JsonStaticDom, FreshAndResetDoNotDependOnUnusedSlotContents) {
  using Document = StaticDom<64>;
  alignas(Document) std::array<std::byte, sizeof(Document)> storage{};
  auto second = std::to_array(R"({"k":[]})");
  for (int pattern : {0x55, 0xaa}) {
    auto first = std::to_array(R"({"a":[1,false,null,{}],"b":"x\ny"})");
    storage.fill(static_cast<std::byte>(pattern));
    auto* doc = pattern == 0x55 ? ::new (storage.data()) Document
                                : ::new (storage.data()) Document{};
    EXPECT_TRUE(doc->empty());
    EXPECT_FALSE(
        hosq::detail::parse_value<Fixed>(*doc, first.data(), first.size() - 1));
    std::string out;
    EXPECT_FALSE(dump<json::Writer<>>(doc->view(), out));
    EXPECT_EQ(out, R"({"a":[1,false,null,{}],"b":"x\ny"})");
    doc->reset();
    EXPECT_FALSE(hosq::detail::parse_value<Fixed>(*doc, second.data(),
                                                  second.size() - 1));
    EXPECT_EQ(doc->view().size(), 1u);
    EXPECT_EQ(doc->view()["k"].size(), 0u);
    std::destroy_at(doc);
  }
}

TEST(JsonStaticDom, InputOwnershipIsExplicit) {
  Document<StaticDom<3>> doc;
  std::string input = R"({"k":"a\tb"})";
  doc.assign(input);
  input.clear();
  ASSERT_FALSE(parse<Fixed>(doc));

  std::string large(256, 'x');
  auto next = R"({"k":")" + large + R"("})";
  doc.assign(std::move(next));
  EXPECT_EQ(doc.view()["k"], "a\tb");
  ASSERT_FALSE(parse<Fixed>(doc));

  std::string loan = "[1]";
  loan.resize(loan.size() + hosq::Document<>::padding_bytes);
  doc.borrow(loan, loan.size() - hosq::Document<>::padding_bytes);
  EXPECT_EQ(doc.view()["k"], large);
  ASSERT_FALSE(parse<Fixed>(doc));
  doc.assign("false");
  EXPECT_EQ(doc.view()[0], 1);
  ASSERT_FALSE(parse<Fixed>(doc));
  EXPECT_EQ(doc.view(), false);

  doc.assign("");
  EXPECT_TRUE(parse<Fixed>(doc));
  EXPECT_FALSE(doc);
  doc.assign("true");
  doc.reset();
}

TEST(JsonStaticDom, FailedParseDiscardsResultAndAllowsReuse) {
  Document<StaticDom<3>> doc{};
  for (std::string bad : {"[1,2,3]", "[1,]", R"("\uD800")", "1 2"}) {
    std::string first = R"({"k":"x\ty"})";
    first.resize(first.size() + hosq::Document<>::padding_bytes);
    doc.borrow(first, first.size() - hosq::Document<>::padding_bytes);
    ASSERT_FALSE(parse<Fixed>(doc));
    bad.resize(bad.size() + hosq::Document<>::padding_bytes);
    doc.borrow(bad, bad.size() - hosq::Document<>::padding_bytes);
    EXPECT_EQ(doc.view()["k"], "x\ty");
    EXPECT_TRUE(parse<Fixed>(doc));
    EXPECT_TRUE(doc.view().empty());
  }
  std::string second = "[1,2]";
  second.resize(second.size() + hosq::Document<>::padding_bytes);
  doc.borrow(second, second.size() - hosq::Document<>::padding_bytes);
  ASSERT_FALSE(parse<Fixed>(doc));
  EXPECT_EQ(doc.view()[1], 2);
  doc.borrow({}, 1);
  EXPECT_EQ(parse<Fixed>(doc).code, ErrorCode::invalid_state);
  EXPECT_FALSE(doc);
}

TEST(JsonStaticDom, LargeUnpaddedInputAndLateOverflow) {
  std::string records = "[";
  for (int i = 0; i < 24; ++i) {
    if (i) records += ',';
    records += R"({"name":"abc\ndef","age":42,"active":true,"items":[1,2]})";
  }
  records += ']';
  constexpr auto count = 1 + 24 * 11;
  StaticDom<count - 1> small;
  auto error =
      hosq::detail::parse_value<Fixed>(small, records.data(), records.size());
  EXPECT_EQ(error.code, ErrorCode::output_too_large);
  EXPECT_TRUE(small.empty());
  StaticDom<count> doc;
  ASSERT_FALSE(
      hosq::detail::parse_value<Fixed>(doc, records.data(), records.size()));
  EXPECT_EQ(doc.view()[23]["items"][1], 2);
  EXPECT_EQ(doc.view()[0]["name"], "abc\ndef");
  EXPECT_EQ(doc.view()[23]["name"], "abc\ndef");
}

TEST(JsonStaticDom, MatchesBorrowedDiagnostics) {
  using Reader = json::ZeroAllocReader<2>;
  StaticDom<16> doc;
  for (std::string bad :
       {"", " ", "1 true", "[[[]]]", "01", "1e+", "1e999", R"("\q")",
        R"(["\uD800"])", "[\"\xc0\x80\"]", "{\"a\":", "[1,]", "[\"\n\"]"}) {
    std::string ref = bad;
    Dom dynamic;
    auto expected =
        hosq::detail::parse_value<Reader>(dynamic, ref.data(), ref.size());
    auto actual = hosq::detail::parse_value<Reader>(doc, bad.data(), bad.size());
    ASSERT_TRUE(expected);
    EXPECT_EQ(expected.code, actual.code) << bad;
    EXPECT_EQ(expected.offset, actual.offset) << bad;
    EXPECT_EQ(expected.detail, actual.detail) << bad;
    EXPECT_TRUE(actual.path.empty());
    EXPECT_TRUE(doc.empty());
  }
  EXPECT_EQ(hosq::detail::parse_value<Reader>(doc, nullptr, 1).code,
            ErrorCode::invalid_state);
  EXPECT_EQ(hosq::detail::parse_value<Reader>(doc, nullptr, 0).code,
            ErrorCode::unexpected_eof);
}

}  // namespace
