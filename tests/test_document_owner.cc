#include <gtest/gtest.h>

#include <array>
#include <string>
#include <type_traits>
#include <utility>

#include "hosq/format/cli/reader.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {
namespace t = hosq::types;
using R = hosq::json::Reader<>;
using Fixed = hosq::json::ZeroAllocReader<8>;

struct User {
  hosq::Field<"name", t::String> name;
  hosq::Field<"id", t::Int32> id;
};

static_assert(!std::copyable<hosq::Document<User>>);
static_assert(std::movable<hosq::Document<User>>);
static_assert(!std::movable<hosq::Document<hosq::StaticDom<5>>>);
static_assert(std::same_as<t::Dom::storage_type, hosq::Dom>);
template <class T>
concept DirectParse = requires(T& t) { hosq::parse<R>(t, "{}"); };
static_assert(!DirectParse<User> && !DirectParse<hosq::Dom>);

TEST(DocumentOwner, MutableValuesAndDomProjection) {
  hosq::Document<> dom;
  dom.assign(R"({"name":"a\nb","id":23})");
  ASSERT_FALSE(hosq::parse<R>(dom));
  (*dom)["id"] = 42;
  hosq::Document<User> user;
  user.assign(dom->view());
  dom.reset();
  ASSERT_FALSE(hosq::parse<hosq::DomReader>(user));
  EXPECT_EQ(*user->name, "a\nb");
  EXPECT_EQ(*user->id, 42);
  *user->id = 13;
  auto other = std::move(user);
  EXPECT_EQ(*other->id, 13);
  EXPECT_EQ(*other->name, "a\nb");
  other.assign("{}");
  EXPECT_TRUE(hosq::parse<R>(other));
  EXPECT_FALSE(other);
  EXPECT_FALSE(other.prepared());
}

TEST(DocumentOwner, CliUsesTheSameEntry) {
  hosq::Document<User> d;
  const std::array args = {"tool", "--id", "17", "--name", "two words"};
  d.assign(hosq::cli::from_argv(5, args.data()));
  ASSERT_FALSE(hosq::parse<hosq::cli::Reader>(d));
  EXPECT_EQ(*d->name, "two words");
  EXPECT_EQ(*d->id, 17);
}

TEST(DocumentOwner, BorrowResetAndReplacement) {
  hosq::Document<> d;
  std::string text = R"({"x":"a\nb"})";
  d.borrow(text.data(), text.size());
  ASSERT_FALSE(hosq::parse<R>(d));
  EXPECT_EQ(d->view()["x"], "a\nb");
  auto cap = d->node_capacity();
  d.reset();
  EXPECT_FALSE(d);
  d.assign("[]");
  ASSERT_FALSE(hosq::parse<R>(d));
  EXPECT_GE(d->node_capacity(), cap);
  d.borrow(nullptr, 1);
  EXPECT_EQ(hosq::parse<R>(d).code, hosq::ErrorCode::invalid_state);
  EXPECT_FALSE(d);
  d.borrow(text);
  d.assign("false");
  ASSERT_FALSE(hosq::parse<R>(d));
  EXPECT_EQ(d->view(), false);
}

template <class T>
concept TemporaryView = requires { T{}.view(); };

static_assert(!TemporaryView<hosq::Document<>>);
static_assert(!TemporaryView<hosq::Document<hosq::StaticDom<3>>>);
static_assert(!std::constructible_from<hosq::Document<User>, std::size_t>);

TEST(DocumentOwner, StableDomViewsAndReservation) {
  hosq::Document<> destination;
  EXPECT_TRUE(destination.view().empty());
  hosq::DomView old;
  {
    hosq::Document<> doc(128);
    EXPECT_FALSE(doc);
    EXPECT_FALSE(doc.prepared());
    EXPECT_TRUE(doc.view().empty());
    doc.assign(R"({"key":"a\nb"})");
    ASSERT_FALSE(hosq::parse<R>(doc));
    EXPECT_GE(doc->node_capacity(), 128u);
    old = doc.view();
    doc.assign("[42]");
    auto middle = std::move(doc);
    // A moved-from document must report an empty view.
    // NOLINTNEXTLINE(bugprone-use-after-move)
    EXPECT_TRUE(doc.view().empty());
    EXPECT_TRUE(middle.prepared());
    destination = std::move(middle);
  }
  EXPECT_EQ(old["key"], "a\nb");
  EXPECT_EQ(destination.view()["key"], "a\nb");
  ASSERT_FALSE(hosq::parse<R>(destination));
  EXPECT_EQ(destination.view()[0], 42);
  destination.reset();
  EXPECT_TRUE(destination.view().empty());
  destination.assign("[");
  EXPECT_TRUE(hosq::parse<R>(destination));
  EXPECT_TRUE(destination.view().empty());
}

TEST(DocumentOwner, StaticUsesNoDynamicFallback) {
  hosq::Document<hosq::StaticDom<3>> d{};
  EXPECT_FALSE(d.prepared());
  EXPECT_TRUE(d.view().empty());
  std::string ok = "[1,2]", over = "[1,2,3]";
  d.borrow(ok);
  ASSERT_FALSE(hosq::parse<Fixed>(d));
  EXPECT_EQ(d.view()[1], 2);
  d.borrow(over);
  EXPECT_EQ(hosq::parse<Fixed>(d).code, hosq::ErrorCode::output_too_large);
  EXPECT_FALSE(d);
  EXPECT_FALSE(d.prepared());
}

TEST(DocumentOwner, EmbeddedDom) {
  struct Wrapped {
    hosq::Field<"part", t::Dom> part;
  };

  hosq::Document<Wrapped> d;
  d.assign(R"({"part":{"id":7}})");
  ASSERT_FALSE(hosq::parse<R>(d));
  EXPECT_EQ(d->part->view()["id"], 7);
}

TEST(DocumentOwner, SmallStagingAndLiveViews) {
  hosq::Document<User> first;
  for (const auto n : {255u, 256u, 257u, 21u}) {
    std::string text = R"({"name":"abc","id":7})";
    text.resize(n, ' ');
    first.reset();
    first.assign(std::string_view(text));
    text.assign(n, 'x');
    auto moved = std::move(first);
    EXPECT_TRUE(moved.prepared());
    ASSERT_FALSE(hosq::parse<R>(moved));
    const auto old = *moved->name;
    moved.assign(R"({"name":"new","id":8})");
    EXPECT_EQ(old, "abc");
    first = std::move(moved);
    EXPECT_EQ(old, "abc");
    ASSERT_FALSE(hosq::parse<R>(first));
    EXPECT_EQ(*first->name, "new");
  }
}

TEST(DocumentOwner, SmallStagingReplacementAndFailure) {
  hosq::Document<> d;
  d.assign("[]");
  d.assign(std::string_view{});
  EXPECT_TRUE(d.prepared());
  EXPECT_TRUE(hosq::parse<R>(d));
  EXPECT_FALSE(d.prepared());
  d.assign("[1]");
  d.assign(std::string("[2]"));
  ASSERT_FALSE(hosq::parse<R>(d));
  EXPECT_EQ(d.view()[0], 2);
  d.reset();
  d.assign("bad");
  std::string wire = "[3]";
  d.borrow(wire);
  ASSERT_FALSE(hosq::parse<R>(d));
  EXPECT_EQ(d.view()[0], 3);
  EXPECT_FALSE(d.prepared());
}

}  // namespace
