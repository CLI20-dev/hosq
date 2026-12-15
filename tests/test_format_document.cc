#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "hosq/detail/conversion/utf8.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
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

namespace {

using namespace hosq;

static_assert(std::is_same_v<yaml::Reader<8>,
                             yaml::Reader<yaml::ParseOption().max_depth(8)>>);
static_assert(
    std::is_same_v<cbor::ZeroAllocReader<8>,
                   cbor::Reader<cbor::ParseOption().max_depth(8).frames(
                       FrameStorage::fixed)>>);
constexpr auto strict_yaml =
    yaml::ParseOption().check_duplication(true).max_depth(8);
static_assert(yaml::Reader<strict_yaml>::options.check_duplication);
static_assert(yaml::Reader<strict_yaml>::options.max_depth == 8);
static_assert(std::is_same_v<yaml::Reader<strict_yaml.check_duplication(false)>,
                             yaml::Reader<8>>);

using StrictYaml = yaml::Reader<yaml::ParseOption().check_duplication(true)>;
using StrictCbor = cbor::Reader<cbor::ParseOption().check_duplication(true)>;
using StrictMsgPack =
    msgpack::Reader<msgpack::ParseOption().check_duplication(true)>;
using StrictBson = bson::Reader<bson::ParseOption().check_duplication(true)>;
using StrictFlexBuffers =
    flexbuffers::Reader<flexbuffers::ParseOption().check_duplication(true)>;

template <class R, class W>
void check_capture() {
  Document<> source;
  source.assign(R"({"items":["","雪","one\ntwo","test"],"other":"hello"})");
  ASSERT_FALSE(parse<json::Reader<>>(source));
  std::string wire;
  ASSERT_FALSE(dump<W>(*source, wire));
  Document<> d;
  for (int i = 0; i < 3; ++i) {
    d.reset();
    d.assign(wire);
    ASSERT_FALSE(parse<R>(d));
    EXPECT_EQ(d->view(), source->view());
    auto copy = *d;
    d->compact();
    EXPECT_EQ(d->view()["items"][1], "雪");
    (*d)["other"] = "changed";
    EXPECT_EQ(d->view()["other"], "changed");
    EXPECT_EQ(copy.view()["other"], "hello");
  }
  for (std::size_t n = 0; n < wire.size(); ++n) {
    auto input = std::string_view(wire).substr(0, n);
    Dom reference;
    auto expected = detail::parse_value<R>(reference, input);
    d.assign(input);
    auto actual = parse<R>(d);
    ASSERT_EQ(actual.code, expected.code) << n;
    ASSERT_EQ(actual.detail, expected.detail) << n;
    ASSERT_EQ(actual.offset, expected.offset) << n;
    ASSERT_EQ(actual.path.size(), expected.path.size()) << n;
    if (actual)
      EXPECT_FALSE(d);
    else
      EXPECT_EQ(d->view(), reference.view());
  }
}

TEST(FormatDocument, CapturePreservesStorageAndErrors) {
  check_capture<bson::Reader<>, bson::Writer<>>();
  check_capture<cbor::Reader<>, cbor::Writer<>>();
  check_capture<msgpack::Reader<>, msgpack::Writer<>>();
  check_capture<flexbuffers::Reader<>, flexbuffers::Writer<>>();
  check_capture<toml::Reader<>, toml::Writer<>>();
  check_capture<yaml::Reader<>, yaml::Writer<>>();
}

TEST(FormatDocument, TextKeysAndEscapedValues) {
  Document<> doc;
  for (std::string_view in : {R"(key = { bare = "abc", "a" = "雪" })",
                              R"(key = { bare = "abc", "a" = "\u96EA" })"}) {
    doc.assign(in);
    ASSERT_FALSE(parse<toml::Reader<>>(doc));
    EXPECT_EQ(doc->view()["key"]["a"], "雪");
  }
  doc.assign("a = { key=1, \"key\"=2 }");
  EXPECT_TRUE(parse<toml::Reader<>>(doc));
  EXPECT_FALSE(doc);
  doc.assign("name: 'it''s'\ntext: |\n  one\n  two\n");
  ASSERT_FALSE(parse<yaml::Reader<>>(doc));
  EXPECT_EQ(doc->view()["name"], "it's");
  EXPECT_EQ(doc->view()["text"], "one\ntwo\n");
}

TEST(FormatDocument, MsgpackNestedKeyLengthHintKeepsFallbackAtTheFirstKey) {
  struct Row {
    Field<"id", types::Int32> id;
    Field<"is", types::Bool> active;
    Field<"name", types::String> name;
  };

  using Rows = types::Array<
      Elem<scan::object | decode::to<Row> | store::assign, encode::value>>;
  const std::string id = "\xa2id\x07";
  const std::string flag = "\xa2is\xc3";
  const std::string name = "\xa4name\xa2ok";
  const std::string start = "\x91\x83";
  for (const auto& fields : {id + flag + name, flag + name + id,
                             name + id + flag, "\xd9\x02id\x07" + name + flag}) {
    Document<Rows> rows;
    rows.assign(start + fields);
    const auto error = parse<msgpack::Reader<>>(rows);
    ASSERT_FALSE(error) << error.detail;
    ASSERT_EQ(rows->value().size(), 1u);
    EXPECT_EQ(*rows->value()[0].id, 7);
    EXPECT_TRUE(*rows->value()[0].active);
    EXPECT_EQ(*rows->value()[0].name, "ok");
  }
  for (const auto& invalid :
       {start, start + name.substr(0, 3), start + static_cast<char>(0xd9),
        start + name + id + id, start + flag + flag + name,
        start + "\xa2ix\x07" + flag + name}) {
    Document<Rows> rows;
    rows.assign(invalid);
    EXPECT_TRUE(parse<msgpack::Reader<>>(rows));
  }
}

TEST(FormatDocument, TomlIntegerArrayResumesInSiblingOrder) {
  Document<> doc;
  doc.assign(
      R"({"a":[-9223372036854775808,0,9223372036854775807,true,[3],-1]})");
  ASSERT_FALSE(parse<json::Reader<>>(doc));
  std::string wire;
  ASSERT_FALSE(dump<toml::Writer<>>(*doc, wire));
  EXPECT_EQ(
      wire,
      "\"a\" = [-9223372036854775808, 0, 9223372036854775807, true, [3], -1]\n");
}

TEST(FormatDocument, YamlWireAndEscapedKeysUseSameDuplicatePolicy) {
  Document<> doc;
  for (auto key : {"plain", R"("pl\x61in")"}) {
    const auto text = std::string("outer:\n  plain: 1\n  ") + key + ": 2\n";
    doc.assign(text);
    ASSERT_FALSE(parse<yaml::Reader<>>(doc));
    std::string wire;
    ASSERT_FALSE(dump<json::Writer<>>(*doc, wire));
    EXPECT_EQ(wire, R"({"outer":{"plain":1,"plain":2}})");
    doc.assign(text);
    EXPECT_TRUE(parse<yaml::Reader<strict_yaml>>(doc));
  }
}

TEST(FormatDocument, FlexNumericPrefixResumesAtAnotherTag) {
  for (auto literal :
       {"-300", "-70000", "-9000000000", "1.5", "1.234567890123"}) {
    Document<> src, out;
    std::string text = R"({"a":[)";
    for (int i = 0; i < 33; ++i) text += std::string(literal) + ",";
    text += R"(true,"tail"],"猫":false})";
    src.assign(text);
    ASSERT_FALSE(parse<json::Reader<>>(src));
    std::string wire;
    ASSERT_FALSE(dump<flexbuffers::Writer<>>(*src, wire));
    out.assign(wire);
    ASSERT_FALSE(parse<flexbuffers::Reader<>>(out));
    EXPECT_EQ(out.view(), src.view());
    const auto key = wire.find("猫");
    ASSERT_NE(key, std::string::npos);
    wire[key] = static_cast<char>(0xff);
    out.assign(wire);
    EXPECT_TRUE(parse<flexbuffers::Reader<>>(out));
  }
}

TEST(FormatDocument, BinaryStringMapsKeepLengthsAndStrictUtf8) {
  struct Messages {
    Field<"labels", types::Mapping<types::String, types::String>> labels;
  } record;

  auto& entries = *record.labels;
  const std::string keys(32, 'k');
  for (int n : {7, 8, 9, 15, 16, 17, 23, 24, 25, 31, 32})
    entries.emplace_back(std::string_view(keys).substr(0, n), "文字");
  entries.emplace_back("国際化", "\xe0\xa0\x80\xed\x9f\xbf");
  entries.emplace_back("embedded", std::string_view("a\0b", 3));
  const auto check = [&]<class W, class R>() -> void {
    std::string wire;
    ASSERT_FALSE(dump<W>(record, wire));
    Document<Messages> out;
    out.assign(wire);
    ASSERT_FALSE(parse<R>(out));
    EXPECT_EQ(out->labels->entries(), entries.entries());
    for (const auto* bad : {"\xed\xa0\x80", "\xe0\x80\x80", "\xef\xbf\x7f"}) {
      const auto invalid = std::string("文字") + bad;
      entries.emplace_back("invalid-key", invalid);
      wire.clear();
      EXPECT_EQ(dump<W>(record, wire).code, ErrorCode::invalid_utf8);
      entries.entries().pop_back();
    }
  };
  check.template operator()<cbor::Writer<>, cbor::Reader<>>();
  check.template operator()<msgpack::Writer<>, msgpack::Reader<>>();
  check.template operator()<bson::Writer<>, bson::Reader<>>();
  entries.emplace_back(std::string_view("null\0key", 8), "value");
  std::string wire;
  EXPECT_EQ(dump<bson::Writer<>>(record, wire).code, ErrorCode::invalid_token);
}

TEST(FormatDocument, MessagePackNumberRunResumesAtDifferentTag) {
  // Signed and unsigned integer encodings may coexist in an array.
  for (int switch_at : {1, 15, 16, 31, 32}) {
    std::string wire{"\xdc\x00\x20", 3};
    for (int i = 0; i < 32; ++i) {
      if (i == switch_at)
        wire.append("\xd3\xff\xff\xff\xff\xff\xff\xff\xff", 9);
      else
        wire.append("\xce\xff\xff\xff\xff", 5);
    }
    Document<> doc;
    doc.assign(wire);
    ASSERT_FALSE(parse<msgpack::Reader<>>(doc));
    for (int i = 0; i < 32; ++i)
      EXPECT_EQ(doc->view()[i], i == switch_at ? -1LL : 4294967295LL);
    wire.pop_back();
    doc.assign(wire);
    EXPECT_TRUE(parse<msgpack::Reader<>>(doc));
    EXPECT_FALSE(doc);
  }
}

TEST(FormatDocument, CborNumberRunChecksRemainingBytesAndTags) {
  for (int switch_at : {1, 15, 16, 31, 32}) {
    std::string wire{"\x98\x20", 2};
    for (int i = 0; i < 32; ++i) {
      if (i == switch_at)
        wire.append("\xfb\x3f\xf8\0\0\0\0\0\0", 9);
      else
        wire.append("\x1a\xff\xff\xff\xff", 5);
    }
    Document<> doc;
    doc.assign(wire);
    ASSERT_FALSE(parse<cbor::Reader<>>(doc));
    for (int i = 0; i < 32; ++i) {
      if (i == switch_at)
        EXPECT_EQ(doc->view()[i], 1.5);
      else
        EXPECT_EQ(doc->view()[i], 4294967295LL);
    }
    wire.pop_back();
    doc.assign(wire);
    EXPECT_TRUE(parse<cbor::Reader<>>(doc));
    EXPECT_FALSE(doc);
  }
}

TEST(FormatDocument, BsonNumericGroupsValidateIndicesAndResume) {
  for (auto value : {"-12345678901", "1.5"}) {
    for (int n : {9, 10, 11, 99, 100, 101, 999, 1000, 1010, 1011}) {
      std::string text = R"({"v":[)";
      for (int i = 0; i < n; ++i) {
        if (i) text += ',';
        text += value;
      }
      if (n % 2) text += R"(,false,{"tail":2})";
      text += "]}";
      Document<> src, out;
      src.assign(text);
      ASSERT_FALSE(parse<json::Reader<>>(src));
      std::string wire;
      ASSERT_FALSE(dump<bson::Writer<>>(*src, wire));
      out.assign(wire);
      ASSERT_FALSE(parse<bson::Reader<>>(out));
      ASSERT_EQ(out.view(), src.view());
      out.assign(wire);
      ASSERT_FALSE(parse<StrictBson>(out));
      ASSERT_EQ(out.view(), src.view());
      if (n != 1010) continue;
      for (auto index : {0, 9, 10, 99, 100, 999, 1000, 1009}) {
        const auto key = std::to_string(index) + '\0';
        const auto marker = static_cast<char>(
            text.find("1.5") != std::string::npos ? 0x01 : 0x12);
        auto pos = wire.find(marker + key);
        ASSERT_NE(pos, std::string::npos);
        for (auto offset : {pos + 1, pos + key.size()}) {
          auto bad = wire;
          bad[offset] = 'x';
          out.assign(bad);
          auto err = parse<bson::Reader<>>(out);
          EXPECT_TRUE(err);
          EXPECT_FALSE(out);
        }
      }
    }
  }
}

TEST(FormatDocument, BsonArrayRequiresCanonicalTerminatedIndices) {
  for (unsigned i : {999U, 1000U, 1001U, 1099U, 1100U, 9999U, 10000U}) {
    const std::string text = std::to_string(i) + '\0';
    for (std::size_t n = 0; n <= text.size(); ++n) {
      const char* p = text.data();
      EXPECT_EQ(bson::detail::match_array_index(p, text.data() + n, i),
                n == text.size());
      EXPECT_EQ(p, text.data() + (n == text.size() ? n : 0));
    }
    for (std::size_t j = 0; j < text.size(); ++j) {
      auto bad = text;
      bad[j] = bad[j] == '0' ? '1' : '0';
      const char* p = bad.data();
      EXPECT_FALSE(
          bson::detail::match_array_index(p, bad.data() + bad.size(), i));
      EXPECT_EQ(p, bad.data());
    }
  }
}

template <class R, class Checked, class W>
void check_keys() {
  // The same length and last byte give every key the same filter bit.
  Document<> doc;
  for (int count : {2, 8, 9, 10}) {
    std::string text = "{";
    for (int i = 0; i < count; ++i) {
      if (i) text += ',';
      text += "\"k" + std::to_string(i) + "end\":0";
    }
    text += '}';
    Document<> source;
    source.assign(text);
    ASSERT_FALSE(parse<json::Reader<>>(source));
    std::string wire;
    ASSERT_FALSE(dump<W>(*source, wire));
    doc.assign(wire);
    ASSERT_FALSE(parse<R>(doc));
    EXPECT_EQ(doc.view(), source.view());
    auto last = wire.find("k" + std::to_string(count - 1) + "end");
    ASSERT_NE(last, std::string::npos);
    wire[last + 1] = '0';
    doc.assign(wire);
    ASSERT_FALSE(parse<R>(doc));
    EXPECT_EQ(doc.view().size(), static_cast<std::size_t>(count));
    doc.assign(wire);
    EXPECT_EQ(parse<Checked>(doc).code, ErrorCode::duplicate_member);
    EXPECT_FALSE(doc);
  }
}

TEST(FormatDocument, CollidingShortKeysBeforeAndAfterPromotion) {
  check_keys<cbor::Reader<>, StrictCbor, cbor::Writer<>>();
  check_keys<msgpack::Reader<>, StrictMsgPack, msgpack::Writer<>>();
  check_keys<bson::Reader<>, StrictBson, bson::Writer<>>();
}

TEST(FormatDocument, RepeatedKeysPreserveBothValuesInOrder) {
  using namespace std::string_view_literals;
  auto check = []<class R, class Checked>(std::string_view wire) -> void {
    Document<> d;
    d.assign(wire);
    ASSERT_FALSE(parse<R>(d));
    d->compact();
    int count = 0;
    d.view().for_each_pair([&](DomView key, DomView value) -> void {
      EXPECT_EQ(key, "a");
      EXPECT_EQ(value, ++count);
    });
    EXPECT_EQ(count, 2);
    d.assign(wire);
    EXPECT_EQ(parse<Checked>(d).code, ErrorCode::duplicate_member);
    EXPECT_FALSE(d);
  };
  check.template operator()<
      json::Reader<>, json::Reader<json::ParseOption().check_duplication(true)>>(
      R"({"a":1,"\u0061":2})");
  check.template operator()<yaml::Reader<>, StrictYaml>("a: 1\na: 2\n");
  check.template operator()<yaml::Reader<>, StrictYaml>(
      "a: 1\n\"\\u0061\": 2\n");
  check.template operator()<flexbuffers::Reader<>, StrictFlexBuffers>(
      "\x61\x00\x02\x03\x04\x02\x01\x02\x01\x02\x04\x04\x04\x24\x01"sv);
  check.template operator()<msgpack::Reader<>, StrictMsgPack>(
      "\x82\xa1\x61\x01\xa1\x61\x02"sv);
  check.template operator()<cbor::Reader<>, StrictCbor>(
      "\xa2\x61\x61\x01\x61\x61\x02"sv);
  check.template operator()<bson::Reader<>, StrictBson>(
      "\x13\0\0\0\x10"
      "a\0\1\0\0\0\x10"
      "a\0\2\0\0\0\0"sv);
}

TEST(FormatDocument, YamlTapeMatchesStandaloneCapture) {
  for (std::string_view input :
       {"rows: [{a: 1, nested: [~, true, -0.5]}, {a: 2, nested: []}]\n",
        "outer: {empty: {}, large: 18446744073709551615, name: 雪}\n",
        "item: &item [1, 2]\ncopy: *item\n", "multi: |\n  hello\n  world\n",
        "key: !!str 123\n", "? [a, b]\n: [c, d]\n",
        "root: [false, {nested: [1, 2]}]\n"}) {
    SCOPED_TRACE(input);
    Dom owned;
    ASSERT_FALSE(detail::parse_value<yaml::Reader<>>(owned, input));
    Document<> d;
    d.assign(input);
    ASSERT_FALSE(parse<StrictYaml>(d));
    EXPECT_EQ(d.view(), owned.view());
    d.assign(input);
    ASSERT_FALSE(parse<yaml::Reader<>>(d));
    auto copy = *d;
    auto moved = std::move(d);
    EXPECT_EQ(moved.view(), owned.view());
    moved->compact();
    moved.reset();
    EXPECT_EQ(copy.view(), owned.view());
  }
}

TEST(FormatDocument, WideTablesPreserveDuplicateDiagnostics) {
  for (int n : {16, 17, 24, 25, 48, 49, 96, 97, 256}) {
    std::string keys;
    std::string yaml_keys;
    for (int i = 0; i < n; ++i) {
      keys += "k" + std::to_string(i) + "=1\n";
      yaml_keys += "k" + std::to_string(i) + ": 1\n";
    }
    Document<> d;
    d.assign(keys);
    ASSERT_FALSE(parse<toml::Reader<>>(d));
    EXPECT_EQ(d.view().size(), static_cast<std::size_t>(n));
    keys += "\"\\u006b0\"=2\n";
    d.assign(keys);
    EXPECT_EQ(parse<toml::Reader<>>(d).code, ErrorCode::duplicate_member);
    yaml_keys += "k0: 2\n";
    d.assign(yaml_keys);
    ASSERT_FALSE(parse<yaml::Reader<>>(d));
    EXPECT_EQ(d.view().size(), static_cast<std::size_t>(n + 1));
    d.assign(yaml_keys);
    auto error = parse<StrictYaml>(d);
    EXPECT_EQ(error.code, ErrorCode::duplicate_member);
    EXPECT_EQ(error.offset, yaml_keys.rfind("k0:"));
  }
}

struct StringList {
  Field<"names", types::Array<types::String>> names;
  Field<"tag", types::Int32> tag;
};

template <class R, class W>
void check_string_lists() {
  StringList src;
  *src.tag = 42;
  Document<StringList> doc;
  for (auto count : {0U, 1U, 15U, 16U, 23U, 24U, 256U}) {
    SCOPED_TRACE(count);
    std::vector<std::string_view> names(count, "alpha");
    *src.names = names;
    if (count) names.back() = "猫𐀀";
    if (count > 1) names.front() = std::string_view("a\0b", 3);
    std::string wire;
    ASSERT_FALSE(dump<W>(src, wire));
    doc.assign(wire);
    ASSERT_FALSE(parse<R>(doc));
    ASSERT_TRUE(std::ranges::equal(*doc->names, *src.names));
    EXPECT_EQ(*doc->tag, 42);
    if (!count) continue;
    auto broken = wire;
    broken.at(broken.find("猫")) = static_cast<char>(0xc0);
    doc.assign(broken);
    EXPECT_EQ(parse<R>(doc).code, ErrorCode::invalid_utf8);
    doc.assign(std::string_view(wire).substr(0, wire.size() - 1));
    EXPECT_TRUE(parse<R>(doc));
    doc.assign(wire);
    ASSERT_FALSE(parse<R>(doc));
    EXPECT_TRUE(std::ranges::equal(*doc->names, *src.names));
  }
  const auto bad = std::string(15, 'a') + static_cast<char>(0x80);
  const std::array<std::string_view, 2> invalid = {"ok", bad};
  *src.names = invalid;
  std::string output;
  EXPECT_EQ(dump<W>(src, output).code, ErrorCode::invalid_utf8);
}

TEST(FormatDocument, BinaryStringListsPreserveTextAndRejectMalformedInput) {
  check_string_lists<msgpack::Reader<>, msgpack::Writer<>>();
  check_string_lists<cbor::Reader<>, cbor::Writer<>>();
  check_string_lists<bson::Reader<>, bson::Writer<>>();
}

TEST(FormatDocument, ShortBinaryTextChecksBothEndsAndOverlap) {
  for (std::size_t size = 1; size <= 18; ++size) {
    std::string s(size, 'a');
    EXPECT_TRUE(detail::valid_binary_owned_utf8(s));
    for (std::size_t i = 0; i < size; ++i) {
      s[i] = static_cast<char>(0x80);
      EXPECT_FALSE(detail::valid_binary_owned_utf8(s));
      s[i] = 'a';
    }
    if (size >= 3) {
      s.replace(size - 3, 3, "雪");
      EXPECT_TRUE(detail::valid_binary_owned_utf8(s));
      s.back() = 'x';
      EXPECT_FALSE(detail::valid_binary_owned_utf8(s));
    }
  }
}

template <class R, class W, class ShallowWriter>
void check_binary_runs() {
  // Include both formats' inline integer limits, longer payloads, and
  // short keys followed by high-bit tags. Resume at a nested container.
  Document<> source, target;
  source.assign(
      R"({"a":-1,"bb":0,"ccc":true,"dddd":false,"eeeee":null,"ffffff":1.25,"ggggggg":255,"hhhhhhhh":65535,"z":4294967295,"雪":[23,-24,24,-25,127,-32,128,-33],"nested":[1,-1,[1.5,2.5],null],"text":["abc","abcd","abcde","abcdef","abcdefg","abcdefgh","abcdefghi"],"last":-1})");
  ASSERT_FALSE(parse<json::Reader<>>(source));
  std::string wire;
  EXPECT_TRUE(dump<ShallowWriter>(*source, wire));
  wire.clear();
  ASSERT_FALSE(dump<W>(*source, wire));
  target.assign(wire);
  ASSERT_FALSE(parse<R>(target));
  EXPECT_EQ(target.view(), source.view());
  std::string out;
  ASSERT_FALSE(dump<W>(*target, out));
  EXPECT_EQ(out, wire);
  for (std::size_t n = 0; n < wire.size(); ++n) {
    target.assign(std::string_view(wire).substr(0, n));
    EXPECT_TRUE(parse<R>(target)) << n;
    EXPECT_FALSE(target);
  }
  auto start = wire.find("hhhhhhhh");
  ASSERT_NE(start, std::string::npos);
  for (std::size_t i = 0; i < 8; ++i) {
    auto invalid = wire;
    invalid[start + i] = static_cast<char>(0x80);
    target.assign(invalid);
    EXPECT_TRUE(parse<R>(target)) << i;
    EXPECT_FALSE(target);
  }
}

TEST(FormatDocument, BinaryRunsPreserveTypesBoundsAndSiblingOrder) {
  check_binary_runs<cbor::Reader<>, cbor::Writer<>, cbor::Writer<1>>();
  check_binary_runs<msgpack::Reader<>, msgpack::Writer<>, msgpack::Writer<1>>();
}

TEST(FormatDocument, ShortJsonSlicesUseOnlyTheirBytes) {
  for (std::size_t n = 0; n <= 33; ++n) {
    const auto key = std::string(n, 'k');
    const auto value = std::string(n, 'v');
    auto wire = R"({")" + key + R"(":")" + value + R"(","after":"a\nb"})";
    const auto expected = wire;
    Document<Dom> doc;
    wire.resize(wire.size() + hosq::Document<>::padding_bytes);
    doc.borrow(wire, wire.size() - hosq::Document<>::padding_bytes);
    ASSERT_FALSE(parse<json::Reader<>>(doc)) << n;
    std::string output;
    ASSERT_FALSE(dump<json::Writer<>>(*doc, output));
    EXPECT_EQ(output, expected) << n;
  }
}

TEST(FormatDocument, TomlDomKeyCollisionsAndCapacityTransitions) {
  for (unsigned count : {2U, 16U, 17U, 64U, 65U}) {
    for (bool duplicate : {false, true}) {
      std::string in = "{";
      for (unsigned i = 0; i < count; ++i) {
        if (i) in += ',';
        if (duplicate && i + 1 == count)
          in += R"("\u006b0":1)";
        else
          in += "\"k" + std::to_string(i) + "\":1";
      }
      in += '}';
      Document<Dom> doc;
      doc.assign(in);
      ASSERT_FALSE(parse<json::Reader<>>(doc));
      std::string out;
      auto err = dump<toml::Writer<>>(*doc, out);
      if (duplicate) {
        EXPECT_TRUE(err) << count;
      } else {
        ASSERT_FALSE(err) << count;
        Document<Dom> decoded;
        decoded.assign(out);
        ASSERT_FALSE(parse<toml::Reader<>>(decoded));
        EXPECT_EQ(decoded.view(), doc.view());
      }
    }
  }
}

TEST(FormatDocument, NumericVectorMixedSiblingsAndIndentation) {
  Document<Dom> doc;
  doc.assign(R"({"items":[1,-1234,2.5,{"v":[4,1.25]},false,"test",-3.25,0]})");
  ASSERT_FALSE(parse<json::Reader<>>(doc));
  auto round_trip = [&]<class W, class R>() -> void {
    std::string bytes;
    ASSERT_FALSE(dump<W>(*doc, bytes));
    Document<Dom> result;
    result.assign(bytes);
    ASSERT_FALSE(parse<R>(result)) << bytes;
    EXPECT_EQ(result.view(), doc.view());
  };
  round_trip.template operator()<flexbuffers::Writer<>, flexbuffers::Reader<>>();
  round_trip.template operator()<yaml::Writer<>, yaml::Reader<>>();
}

struct NestedItem {
  Field<"id", types::Int32> id;
  Field<"name", types::String> name;
  Field<"ok", types::Bool> ok;
};

using ItemCodec =
    Elem<scan::object | decode::to<NestedItem> | store::assign, encode::value>;

struct NestedBatch {
  Field<"rows", types::Array<ItemCodec>> rows;
  Field<"after", types::Int32> after;
};

template <class R, class W>
void check_nested_batch() {
  Document<> src;
  src.assign(
      R"({"after":8,"rows":[{"ok":true,"name":"雪","id":4},{"name":"ab","id":-2,"ok":false}]})");
  ASSERT_FALSE(parse<json::Reader<>>(src));
  std::string bytes;
  ASSERT_FALSE(dump<W>(*src, bytes));
  Document<NestedBatch> doc;
  doc.assign(bytes);
  ASSERT_FALSE(parse<R>(doc));
  ASSERT_EQ((*doc->rows).size(), 2u);
  EXPECT_EQ(*(*doc->rows)[0].name, "雪");
  EXPECT_EQ(*(*doc->rows)[1].id, -2);
  EXPECT_FALSE(*(*doc->rows)[1].ok);
  EXPECT_EQ(*doc->after, 8);
  if constexpr (std::is_same_v<R, StrictBson>) {
    const auto idx =
        bytes.find(std::string("\x03"
                               "1\0",
                               3));
    ASSERT_NE(idx, std::string::npos);
    bytes[idx + 1] = '2';
    doc.assign(bytes);
    EXPECT_EQ(parse<R>(doc).code, ErrorCode::invalid_token);
  }
  src.assign(
      R"({"rows":[{"name":"a","id":2,"ok":true},{"ok":false,"id":2}],"after":0})");
  ASSERT_FALSE(parse<json::Reader<>>(src));
  bytes.clear();
  ASSERT_FALSE(dump<W>(*src, bytes));
  doc.assign(bytes);
  EXPECT_EQ(parse<R>(doc).code, ErrorCode::missing_required);
}

TEST(FormatDocument, NestedRecordFieldsResumeAfterOutOfOrderKeys) {
  check_nested_batch<StrictBson, bson::Writer<>>();
  check_nested_batch<StrictCbor, cbor::Writer<>>();
  check_nested_batch<StrictMsgPack, msgpack::Writer<>>();
  check_nested_batch<StrictYaml, yaml::Writer<>>();
}

TEST(FormatDocument, YamlRecordFieldsResumeAtAliasAndDuplicate) {
  Document<NestedBatch> doc;
  doc.assign(
      "after: 3\nrows:\n  - name: &n snow\n    id: 1\n    ok: true\n  - ok: "
      "false\n    name: *n\n    id: 2\n");
  ASSERT_FALSE(parse<yaml::Reader<>>(doc));
  ASSERT_EQ((*doc->rows).size(), 2u);
  EXPECT_EQ(*(*doc->rows)[1].name, "snow");
  doc.assign(
      "after: 3\nrows:\n  - name: a\n    id: 1\n    name: b\n    ok: true\n");
  EXPECT_TRUE(parse<yaml::Reader<>>(doc));
}

struct Dictionary {
  Field<"words", types::Mapping<types::String, types::String>> words;
  Field<"after", types::Int32> after;
};

template <class R, class W>
void check_string_mapping() {
  Document<> src;
  src.assign(R"({"after":7,"words":{"a":"雪","a":"second","b":""}})");
  ASSERT_FALSE(parse<json::Reader<>>(src));
  std::string bytes;
  ASSERT_FALSE(dump<W>(*src, bytes));
  Document<Dictionary> doc;
  doc.assign(bytes);
  ASSERT_FALSE(parse<R>(doc));
  const auto& entries = (*doc->words).entries();
  ASSERT_EQ(entries.size(), 3u);
  EXPECT_EQ(entries[0].second, "雪");
  EXPECT_EQ(entries[1].first, entries[0].first);
  EXPECT_EQ(entries[1].second, "second");
  EXPECT_TRUE(entries[2].second.empty());
  EXPECT_EQ(*doc->after, 7);
  const auto bad = bytes.find("second");
  ASSERT_NE(bad, std::string::npos);
  bytes[bad] = static_cast<char>(0xff);
  doc.assign(bytes);
  EXPECT_EQ(parse<R>(doc).code, ErrorCode::invalid_utf8);
}

TEST(FormatDocument, NestedStringMappingKeepsOrderAndChecksText) {
  check_string_mapping<bson::Reader<>, bson::Writer<>>();
  check_string_mapping<cbor::Reader<>, cbor::Writer<>>();
  check_string_mapping<msgpack::Reader<>, msgpack::Writer<>>();
}

TEST(BinaryFrames, RollbackAcrossReservedDepth) {
  auto exercise = []<class Reader, class Writer>() -> void {
    for (const auto n : {3, 4, 5, 9, 18}) {
      std::string text = "42";
      for (int i = 0; i < n; ++i) text = R"({"x":)" + text + "}";
      Document<> doc;
      doc.assign(text);
      ASSERT_FALSE(parse<json::Reader<>>(doc));
      std::string bytes;
      ASSERT_FALSE(dump<Writer>(*doc, bytes));
      Reader reader;
      typename Reader::state_type state;
      reader.reset(state, bytes);
      ASSERT_TRUE(reader.next_token(state));
      auto first = state.checkpoint();
      for (int i = 1; i < n; ++i) {
        ASSERT_TRUE(reader.next_token(state));
        ASSERT_TRUE(reader.next_token(state));
      }
      ASSERT_EQ(state.frames.size(), static_cast<std::size_t>(n));
      auto deep = state.checkpoint();
      reader.reset(state, bytes);
      state.rollback(std::move(deep));
      ASSERT_TRUE(reader.next_token(state));
      EXPECT_EQ(state.token.type, TokenType::Scalar);
      state.rollback(std::move(first));
      EXPECT_EQ(state.frames.size(), 1u);
      while (state.token.type != TokenType::End) {
        ASSERT_TRUE(reader.next_token(state));
      }
      EXPECT_FALSE(reader.error(state));
    }
  };
  exercise.template operator()<msgpack::Reader<>, msgpack::Writer<>>();
  exercise.template operator()<cbor::Reader<>, cbor::Writer<>>();
  exercise.template operator()<bson::Reader<>, bson::Writer<>>();
}

}  // namespace
