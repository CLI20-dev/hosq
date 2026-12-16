#include <gtest/gtest.h>

#include <concepts>
#include <string>
#include <string_view>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/cli/reader.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;

template <class T>
concept CanCheckKeys = requires(T config) { config.check_duplication(true); };
template <class T>
concept CanUseJit = requires(T config) { config.jit(true); };

static_assert(!CanCheckKeys<toml::ParseOption> && !CanCheckKeys<cli::ParseOption>);
static_assert(!CanUseJit<cbor::ParseOption> && !CanUseJit<yaml::ParseOption>);
static_assert(std::same_as<yaml::Reader<yaml::ParseOption().check_duplication(true)>,
                           yaml::Reader<yaml::ReaderOptions{.check_duplication = true}>>);
static_assert(std::same_as<toml::Reader<toml::ParseOption().check_utf8(false)>::input_type,
                           toml::Reader<>::input_type>);
static_assert(!toml::Reader<toml::ParseOption().check_utf8(false)>::options.check_utf8);
static_assert(!cli::Reader<void, cli::ParseOption().check_utf8(false)>::options.check_utf8);
static_assert(!std::same_as<cbor::ReaderOptions, msgpack::ReaderOptions>);
static_assert(!std::same_as<bson::WriterOptions, cbor::WriterOptions>);
static_assert(!std::same_as<toml::ReaderOptions, toml::WriterOptions>);
template <class Option>
constexpr auto fixed = Option{}.frames(FrameStorage::fixed).max_depth(12);
static_assert(std::same_as<cbor::Reader<fixed<cbor::ParseOption>>, cbor::ZeroAllocReader<12>>);
static_assert(std::same_as<bson::Reader<fixed<bson::ParseOption>>, bson::ZeroAllocReader<12>>);
static_assert(
    std::same_as<msgpack::Reader<fixed<msgpack::ParseOption>>, msgpack::ZeroAllocReader<12>>);
static_assert(std::same_as<flexbuffers::Reader<fixed<flexbuffers::ParseOption>>,
                           flexbuffers::ZeroAllocReader<12>>);

struct Text {
  Field<"name", cursor_test::Text> name;
};

struct View {
  Field<"name", types::String> name;
};

template <class R, class T>
auto read(Document<T>& doc, std::string_view wire) {
  doc.assign(wire);
  return parse<R>(doc);
}

template <class Strict, class Trusted, class Writer>
void check_text() {
  static_assert(Strict::options.check_utf8);
  static_assert(!Trusted::options.check_utf8);
  Text row;
  *row.name = "日本語 smiling 😀";
  std::string wire;
  ASSERT_FALSE(dump<Writer>(row, wire));
  Document<Text> owned;
  Document<View> view;
  Document<> dom;
  ASSERT_FALSE(read<Strict>(owned, wire));
  ASSERT_FALSE(read<Trusted>(owned, wire));
  EXPECT_EQ(*owned->name, *row.name);
  ASSERT_FALSE(read<Trusted>(view, wire));
  EXPECT_EQ(*view->name, *row.name);
  ASSERT_FALSE(read<Trusted>(dom, wire));
  EXPECT_EQ(dom->view()["name"], *row.name);

  // Deliberately violate the UTF-8 precondition to distinguish the two readers.
  const auto pos = wire.find("日本語");
  ASSERT_NE(pos, std::string::npos);
  wire[pos] = '\xff';
  (*row.name)[0] = '\xff';
  EXPECT_TRUE(read<Strict>(owned, wire));
  EXPECT_TRUE(read<Strict>(view, wire));
  EXPECT_TRUE(read<Strict>(dom, wire));
  ASSERT_FALSE(read<Trusted>(owned, wire));
  EXPECT_EQ(*owned->name, *row.name);
  ASSERT_FALSE(read<Trusted>(view, wire));
  EXPECT_EQ(*view->name, *row.name);
  ASSERT_FALSE(read<Trusted>(dom, wire));
  EXPECT_EQ(dom->view()["name"], *row.name);
}

TEST(ReaderUtf8, Json) {
  check_text<json::Reader<>, json::Reader<json::ParseOption().check_utf8(false)>, json::Writer<>>();
}

TEST(ReaderUtf8, Toml) {
  check_text<toml::Reader<>, toml::Reader<toml::ParseOption().check_utf8(false)>, toml::Writer<>>();
}

TEST(ReaderUtf8, Yaml) {
  check_text<yaml::Reader<>, yaml::Reader<yaml::ParseOption().check_utf8(false)>, yaml::Writer<>>();
}

TEST(ReaderUtf8, MessagePack) {
  check_text<msgpack::Reader<>, msgpack::Reader<msgpack::ParseOption().check_utf8(false)>,
             msgpack::Writer<>>();
}

TEST(ReaderUtf8, Cbor) {
  check_text<cbor::Reader<>, cbor::Reader<cbor::ParseOption().check_utf8(false)>, cbor::Writer<>>();
}

TEST(ReaderUtf8, Bson) {
  check_text<bson::Reader<>, bson::Reader<bson::ParseOption().check_utf8(false)>, bson::Writer<>>();
}

TEST(ReaderUtf8, FlexBuffers) {
  check_text<flexbuffers::Reader<>,
             flexbuffers::Reader<flexbuffers::ParseOption().check_utf8(false)>,
             flexbuffers::Writer<>>();
}

TEST(ReaderUtf8, Cli) {
  using R = cli::Reader<View, cli::ParseOption().check_utf8(false)>;
  Document<View> doc;
  EXPECT_TRUE(read<cli::Reader<View>>(doc, "--name t\xff"));
  ASSERT_FALSE(read<R>(doc, "--name t\xff"));
  EXPECT_EQ(*doc->name, "t\xff");
}

TEST(ReaderUtf8, ExplicitValidationStillRuns) {
  using R = msgpack::Reader<msgpack::ParseOption().check_utf8(false)>;
  using Validated =
      Elem<scan::scalar | decode::string_source | validate::utf8 | store::assign, noop_encoder>;
  Validated field;
  EXPECT_EQ(hosq::detail::decode_into<R>(field, "\xa1\xff").code, ErrorCode::invalid_utf8);
}

TEST(ReaderUtf8, SyntaxAndDuplicates) {
  using namespace hosq::json;
  constexpr auto trusted = ParseOption().check_utf8(false);
  using R = Reader<trusted.check_duplication(true)>;
  static_assert(Reader<trusted.check_utf8(true)>::options.check_utf8);
  static_assert(R::options.check_duplication && !R::options.check_utf8);
  Document<> d;
  EXPECT_TRUE(read<R>(d, R"({"key":1,"k\u0065y":2})"));
  EXPECT_TRUE(read<R>(d, R"({"name":"\uD800"})"));
  EXPECT_TRUE(read<R>(d, R"({"name":"\q"})"));
  EXPECT_TRUE(read<R>(d, "{\"name\":\"x\n\"}"));
  EXPECT_TRUE(read<yaml::Reader<yaml::ParseOption().check_utf8(false)>>(d, "name: abc\x01\n"));
  EXPECT_TRUE(read<toml::Reader<toml::ParseOption().check_utf8(false)>>(d, "name=1\nname=2\n"));
  EXPECT_TRUE(read<cbor::Reader<cbor::ParseOption().check_utf8(false)>>(d, "\x67hi"));
  EXPECT_TRUE(read<msgpack::Reader<msgpack::ParseOption().check_utf8(false)>>(d, "\xa7hi"));
}

TEST(ReaderUtf8, JsonBoundaries) {
  using R = json::Reader<json::ParseOption().check_utf8(false)>;
  for (std::size_t n : {15, 16, 31, 32, 63, 64, 8192, 65536}) {
    auto text = std::string(n, 'x') + "\xff\n";
    auto wire = R"({"name":")" + text.substr(0, n + 1) + R"(\n"})";
    Document<> d;
    ASSERT_FALSE(read<R>(d, wire));
    EXPECT_EQ(d->view()["name"], text);
    Document<Text> t;
    ASSERT_FALSE(read<R>(t, wire));
    EXPECT_EQ(*t->name, text);
    wire.pop_back();
    EXPECT_TRUE(read<R>(t, wire));
    EXPECT_TRUE(read<R>(d, wire));
  }
  Document<StaticDom<4>> doc;
  std::string input = "{\"name\":\"\xff\"}";
  input.resize(input.size() + hosq::Document<>::padding_bytes);
  doc.borrow(input, input.size() - hosq::Document<>::padding_bytes);
  using Fixed = json::Reader<json::ParseOption().check_utf8(false).frames(FrameStorage::fixed)>;
  ASSERT_FALSE(parse<Fixed>(doc));
  EXPECT_EQ(doc->view()["name"], "\xff");
}

TEST(ReaderUtf8, BinaryOptionsStayIndependent) {
  using namespace hosq::cbor;
  using R = Reader<ParseOption().check_utf8(false).check_duplication(true).max_depth(8)>;
  static_assert(R::options.max_depth == 8);
  static_assert(!R::options.check_utf8 && R::options.check_duplication);
  Document<> doc;
  ASSERT_FALSE(read<R>(doc, "\xa1\x61\xff\x61\xfe"));
  EXPECT_TRUE(read<R>(doc, "\xa2\x61\xff\x61\xfe\x61\xff\x61\xfd"));
}

}  // namespace
