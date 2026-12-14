#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <utility>

#include "hosq/detail/conversion/utf8.hh"
#include "hosq/document.hh"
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

namespace {

using namespace hosq;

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

template <class R, class W>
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
    EXPECT_EQ(parse<R>(doc).code, ErrorCode::duplicate_member);
    EXPECT_FALSE(doc);
  }
}

TEST(FormatDocument, CollidingShortKeysBeforeAndAfterPromotion) {
  check_keys<cbor::Reader<>, cbor::Writer<>>();
  check_keys<msgpack::Reader<>, msgpack::Writer<>>();
  check_keys<bson::Reader<>, bson::Writer<>>();
}

TEST(FormatDocument, ShortBinaryTextChecksBothEndsAndOverlap) {
  for (std::size_t size = 1; size <= 12; ++size) {
    std::string s(size, 'a');
    EXPECT_TRUE(detail::valid_binary_text(s));
    for (std::size_t i = 0; i < size; ++i) {
      s[i] = static_cast<char>(0x80);
      EXPECT_FALSE(detail::valid_binary_text(s));
      s[i] = 'a';
    }
    if (size >= 3) {
      s.replace(size - 3, 3, "雪");
      EXPECT_TRUE(detail::valid_binary_text(s));
      s.back() = 'x';
      EXPECT_FALSE(detail::valid_binary_text(s));
    }
  }
}

}  // namespace
