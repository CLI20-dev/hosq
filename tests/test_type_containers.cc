#include <gtest/gtest.h>

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/types.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;
namespace t = hosq::types;
using EC = ErrorCode;

template <class R, class E>
auto read(E& value, std::string_view input) -> Error {
  hosq::detail::Decoder<R> decoder;
  return decoder.decode(value, input);
}

template <class W, class E>
auto write(const E& value, Error* error = nullptr) -> std::string {
  std::string output;
  const auto writer_error = hosq::dump<W>(value, output);
  const bool ok = writer_error.is_ok();
  if (error)
    *error = writer_error;
  else
    EXPECT_TRUE(ok) << writer_error.detail;
  return output;
}
template <class S>
using ObjectValue =
    Elem<scan::object | decode::to<S> | store::assign, encode::value>;

struct Child {
  Entry<Key<"n">, t::Int<int>> n;
};

struct Schema {
  Entry<Key<"title">, cursor_test::Text> title;
  Entry<Key<"matrix">, cursor_test::List<cursor_test::List<t::Int<int>>>> matrix;
  hosq::Field<"note", cursor_test::Text> note;
  Entry<Key<"child">, ObjectValue<Child>> child;
};

using Document = ObjectValue<Schema>;
static_assert(detail::ElemT<t::Array<t::Int<int>>>);
static_assert(std::same_as<typename t::Array<t::Int<int>>::storage_type,
                           std::span<const int>>);
static_assert(
    std::same_as<typename t::Mapping<t::String, t::Int<int>>::storage_type,
                 MappingValue<std::string_view, int>>);

struct ArrayFields {
  Field<"pair", t::Array<t::Int32>> pair;
  Field<"samples", t::Array<t::Float64>> samples;
  Field<"scores", t::Array<t::Int32>> scores;
};

TEST(TypeContainers, ProjectedSpansValidateAndGrow) {
  using Rows = t::Array<ObjectValue<ArrayFields>>;
  hosq::Document<Rows> rows;
  for (int n : {0, 1, 2, 3, 15, 16, 17, 31, 32, 33, 256}) {
    std::string values = "[";
    for (int i = 0; i < n; ++i) values += (i ? ",1" : "1");
    values += "]";
    rows.assign(R"([{"pair":[1,2],"samples":)" + values + R"(,"scores":)" +
                values + "}]");
    ASSERT_FALSE(parse<json::Reader<>>(rows));
    ASSERT_EQ(rows->value().size(), 1u);
    auto& row = rows->value().front();
    EXPECT_EQ(row.samples->size(), static_cast<std::size_t>(n));
    EXPECT_EQ(row.scores->size(), static_cast<std::size_t>(n));
  }
}

TEST(TypeContainers, NumericRecordRowsCommitOnlyCompleteArrays) {
  using Rows = t::Array<ObjectValue<ArrayFields>>;
  std::string text = "[";
  for (int i = 0; i < 20; ++i) {
    if (i) text += ",";
    text += i % 2 ? R"({"pair":[-123,456],"scores":[7,8,9],"samples":[-0.25]})"
                  : R"({"samples":[],"scores":[],"pair":[0,-7654321]})";
  }
  auto check = [&]<class R>() -> void {
    hosq::Document<Rows> rows;
    rows.assign(text + "]");
    ASSERT_FALSE(parse<R>(rows));
    ASSERT_EQ(rows->value().size(), 20u);
    for (std::size_t i = 0; i < 20; ++i) {
      const auto& row = rows->value()[i];
      ASSERT_EQ(row.scores->size(), i % 2 ? 3u : 0u);
      EXPECT_EQ((*row.pair)[1], i % 2 ? 456 : -7654321);
      if (i % 2) EXPECT_EQ(row.scores->back(), 9);
    }
    for (auto tail : {R"({"pair":[1,2],"samples":[1,],"scores":[]})",
                      R"({"scores":[1,"x"],"samples":[],"pair":[1,2]})",
                      R"({"pair":[1,2],"samples":[],"scores":[],"pair":[3,4]})",
                      R"({"pair":[1,2],"scores":[]})"}) {
      rows.assign(text + "," + tail + "]");
      EXPECT_TRUE(parse<R>(rows));
    }
  };
  check.template operator()<json::Reader<>>();
  check.template operator()<json::SimpleReader>();
  hosq::Document<Rows> rows;
  rows.assign(text + "]");
  EXPECT_EQ(parse<json::FastReader<2>>(rows).code, EC::depth_limit_exceeded);
  rows.assign(text + "]");
  ASSERT_FALSE(parse<json::FastReader<3>>(rows));
}

TEST(TypeContainers, DirectNumericArraysPreserveValuesAndErrors) {
  struct Input {
    Field<"values", cursor_test::List<t::Float64>> values;
    Field<"ids", cursor_test::List<t::Int64>> ids;
  };

  for (int n : {0, 1, 2, 3, 8, 17, 128, 4097}) {
    std::string values, ids;
    for (int i = 0; i < n; ++i) {
      if (i) {
        values += ", ";
        ids += ",";
      }
      values += (i % 2 ? "1.25e2" : "-0.5");
      ids += std::to_string(i);
    }
    auto src = R"({"values":[)" + values + R"(],"ids":[)" + ids + "]}";
    Input doc;
    ASSERT_FALSE(hosq::detail::parse_value<json::Reader<>>(doc, src));
    ASSERT_EQ(doc.ids->size(), static_cast<std::size_t>(n));
    ASSERT_EQ(doc.values->size(), static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
      EXPECT_EQ((*doc.ids)[i], i);
      EXPECT_EQ((*doc.values)[i], i % 2 ? 125. : -0.5);
    }
  }
  for (auto src :
       {R"({"values":[0,1,2,],"ids":[]})", R"({"values":[1e],"ids":[]})",
        R"({"values":[],"ids":[1,02]})", R"({"values":[],"ids":[1,2)"}) {
    Input doc;
    EXPECT_TRUE(hosq::detail::parse_value<json::Reader<>>(doc, src));
  }
}

TEST(TypeContainers, DefiniteArrayHintsAreBoundedAndDoNotValidateElements) {
  auto check = []<class R>(std::string definite, std::string oversized,
                           std::string_view invalid,
                           std::string_view indefinite) -> auto {
    struct Wide {
      std::array<char, 16384> bytes;
    };
    auto hint = [&](std::string_view wire) -> auto {
      R reader;
      typename R::state_type state;
      reader.reset(state, wire);
      EXPECT_TRUE(reader.next_token(state));
      return ext::DecodeArraySizeHint<R, Wide>{}(state);
    };
    definite.append(255, '\x01');
    EXPECT_EQ(hint(definite), 64U);  // 1 MiB / sizeof(Wide).
    EXPECT_EQ(hint(oversized), 0U);
    cursor_test::List<t::Int32> decoded;
    ASSERT_TRUE(read<R>(decoded, definite).is_ok());
    EXPECT_EQ(decoded.value().size(), 255U);
    EXPECT_EQ(read<R>(decoded, oversized).code, EC::unexpected_eof);
    EXPECT_EQ(read<R>(decoded, invalid).code, EC::type_mismatch);
    if (!indefinite.empty()) {
      EXPECT_EQ(hint(indefinite), 0U);
      EXPECT_TRUE(read<R>(decoded, indefinite).is_ok());
      EXPECT_EQ(decoded.value(), (std::vector<std::int32_t>{1}));
    }
  };
  check.template operator()<cbor::Reader<>>(
      "\x98\xff", "\x9a\xff\xff\xff\xff\x01", "\x82\x01\xf5", "\x9f\x01\xff");
  check.template operator()<msgpack::Reader<>>(std::string("\xdc\x00\xff", 3),
                                               "\xdd\xff\xff\xff\xff\x01",
                                               "\x92\x01\xc3", "");
}

TEST(TypeContainers, NestedArrayStrictShapeAndReset) {
  cursor_test::List<cursor_test::List<t::Int<int>>> value;
  ASSERT_TRUE(read<json::SimpleReader>(value, "[[1,2],[],[3]]").is_ok());
  EXPECT_EQ(value.value(), (std::vector<std::vector<int>>{{1, 2}, {}, {3}}));
  ASSERT_TRUE(read<json::SimpleReader>(value, "[]").is_ok());
  EXPECT_TRUE(value.value().empty());
  for (auto input : {"{}", "null", "1", "\"text\"", "[1]"})
    EXPECT_EQ(read<json::SimpleReader>(value, input).code, EC::type_mismatch);
  t::Mapping<cursor_test::Text, t::Int<int>> map;
  EXPECT_EQ(read<json::SimpleReader>(map, "[]").code, EC::type_mismatch);
}

TEST(TypeContainers, OptionalDistinguishesEmptyStringNullAndMissingStorage) {
  Elem<decode::optional<cursor_test::Text> | store::assign, encode::value> value;
  EXPECT_FALSE(value.value().has_value());
  Error error;
  (void)write<msgpack::Writer<>>(value, &error);
  EXPECT_EQ(error.code, EC::invalid_object_state);
  ASSERT_TRUE(read<json::SimpleReader>(value, R"("")").is_ok());
  ASSERT_TRUE(value.value().has_value());
  EXPECT_TRUE(value.value()->empty());
  EXPECT_EQ(write<json::CompactWriter<>>(value), R"("")");
  EXPECT_EQ(read<json::SimpleReader>(value, "null").code, EC::type_mismatch);

  Elem<decode::optional<t::Null> | store::assign, encode::value> null;
  ASSERT_TRUE(read<json::SimpleReader>(null, "null").is_ok());
  EXPECT_TRUE(null.value().has_value());
  EXPECT_EQ(write<json::CompactWriter<>>(null), "null");
}

TEST(TypeContainers, JsonStringMappingKeepsInputPairsUnlessReaderChecksKeys) {
  using Messages = t::Mapping<cursor_test::Text, cursor_test::Text>;
  using Checked = json::Reader<json::ParseOption().check_duplication(true)>;

  struct Doc {
    Field<"messages", Messages> messages;
  };

  for (auto input : {R"({"messages":{"a":"1","b":"2","a":"3"}})",
                     R"({"messages":{"a":"1","b":"2","\u0061":"3"}})"}) {
    Doc doc;
    ASSERT_FALSE(hosq::detail::parse_value<json::Reader<>>(doc, input));
    EXPECT_EQ(doc.messages->entries(),
              (std::vector<std::pair<std::string, std::string>>{
                  {"a", "1"}, {"b", "2"}, {"a", "3"}}));
    EXPECT_EQ(write<json::Writer<>>(doc),
              R"({"messages":{"a":"1","b":"2","a":"3"}})");
    Doc checked;
    EXPECT_EQ(hosq::detail::parse_value<Checked>(checked, input).code,
              EC::duplicate_member);
  }
  Messages root;
  ASSERT_FALSE(
      hosq::detail::parse_value<json::Reader<>>(root, R"({"a":"1","a":"2"})"));
  EXPECT_EQ(write<json::Writer<>>(root), R"({"a":"1","a":"2"})");
  Doc repeated;
  EXPECT_EQ(hosq::detail::parse_value<json::Reader<>>(
                repeated, R"({"messages":{},"messages":{}})")
                .code,
            EC::duplicate_member);
}

TEST(TypeContainers, RepeatedKeysDoNotSkipValidationOfLaterValues) {
  using Strings = t::Mapping<cursor_test::Text, cursor_test::Text>;
  Strings values;
  auto err = hosq::detail::parse_value<json::Reader<>>(
      values, R"({"a":"ok","a":"bad\q"})");
  EXPECT_EQ(err.code, EC::invalid_escape);
  EXPECT_EQ(err.path, (ErrorPath{PathSegment::key("a", 1)}));
}

TEST(TypeContainers, TomlInlineTablesKeepFormatLevelUniqueness) {
  struct Doc {
    Field<"messages", t::Mapping<cursor_test::Text, cursor_test::Text>> messages;
  };

  for (int n : {2, 16, 17, 128, 129}) {
    std::string text = "messages = {";
    for (int i = n; i > 0; --i) {
      if (i != n) text += ", ";
      text += "k" + std::to_string(i) + " = \"a\"";
    }
    Doc valid;
    ASSERT_FALSE(hosq::detail::parse_value<toml::Reader<>>(valid, text + "}"));
    ASSERT_EQ(valid.messages->size(), static_cast<std::size_t>(n));
    std::string output;
    ASSERT_FALSE(dump<toml::Writer<>>(valid, output));
    Doc invalid;
    EXPECT_EQ(hosq::detail::parse_value<toml::Reader<>>(
                  invalid, text + ", k" + std::to_string(n) + " = \"b\"}")
                  .code,
              EC::duplicate_member);
    valid.messages->emplace_back("k" + std::to_string(n), "b");
    output.clear();
    EXPECT_EQ(dump<toml::Writer<>>(valid, output).code, EC::duplicate_member);
  }
}

TEST(TypeContainers, MappingDuplicatesAndPairedMutations) {
  t::Mapping<cursor_test::Text, t::Int<int>> value;
  ASSERT_FALSE(read<json::SimpleReader>(value, R"({"x":1,"\u0078":2})"));
  EXPECT_EQ(value.value().entries(),
            (std::vector<std::pair<std::string, int>>{{"x", 1}, {"x", 2}}));
  EXPECT_EQ(write<json::CompactWriter<>>(value), R"({"x":1,"x":2})");
  decltype(value) repeated;
  ASSERT_FALSE(
      read<msgpack::Reader<>>(repeated, write<msgpack::Writer<>>(value)));
  EXPECT_EQ(repeated.value().entries(), value.value().entries());
  value.value().entries().erase(value.value().begin());
  value.value().emplace_back("y", 3);
  std::swap(value.value().entries()[0], value.value().entries()[1]);
  EXPECT_EQ(write<json::CompactWriter<>>(value), R"({"y":3,"x":2})");
  decltype(value) decoded;
  ASSERT_TRUE(
      read<msgpack::Reader<>>(decoded, write<msgpack::Writer<>>(value)).is_ok());
  EXPECT_EQ(decoded.value().entries(), value.value().entries());
  t::Mapping<t::Int<int>, t::Int<int>> numeric;
  ASSERT_FALSE(read<msgpack::Reader<>>(
      numeric, std::string("\x82\x01\x02\xcc\x01\x03", 6)));
  EXPECT_EQ(numeric->entries(),
            (std::vector<std::pair<int, int>>{{1, 2}, {1, 3}}));
}

TEST(TypeContainers, MessagePackKeepsRepeatedComplexKeys) {
  t::Mapping<cursor_test::List<t::Int<int>>, cursor_test::Text> arrays;
  auto input = std::string("\x82\x91\x01\xa1", 4) + "a" +
               std::string("\x91\xcc\x01\xa1", 4) + "b";
  ASSERT_FALSE(read<msgpack::Reader<>>(arrays, input));
  ASSERT_EQ(arrays->size(), 2u);
  EXPECT_NE(arrays->entries()[0].second, arrays->entries()[1].second);
  t::Mapping<t::Mapping<cursor_test::Text, t::Int<int>>, t::Int<int>> objects;
  input = std::string("\x82\x82\xa1", 3) + "a" + std::string("\x01\xa1", 2) +
          "b" + std::string("\x02\x03\x82\xa1", 4) + "b" +
          std::string("\x02\xa1", 2) + "a" + std::string("\x01\x04", 2);
  ASSERT_FALSE(read<msgpack::Reader<>>(objects, input));
  ASSERT_EQ(objects->size(), 2u);
  EXPECT_NE(objects->entries()[0].second, objects->entries()[1].second);
  t::Mapping<ObjectValue<Child>, t::Int<int>> records;
  input = std::string("\x82\x81\xa1", 3) + "n" +
          std::string("\x01\x02\x81\xa1", 4) + "n" + std::string("\x01\x03", 2);
  ASSERT_FALSE(read<msgpack::Reader<>>(records, input));
  ASSERT_EQ(records->size(), 2u);
  EXPECT_NE(records->entries()[0].second, records->entries()[1].second);
}

TEST(TypeContainers, MappingKeysRetainMemberOrderDuringEncoding) {
  t::Mapping<t::Mapping<cursor_test::Text, t::Int<int>>, t::Int<int>> objects;
  MappingValue<std::string, int> key;
  key.entries() = {{"a", 1}, {"b", 2}};
  objects.value().emplace_back(key, 3);
  std::swap(key.entries()[0], key.entries()[1]);
  objects.value().emplace_back(key, 4);
  const auto encoded = write<msgpack::Writer<>>(objects);
  decltype(objects) decoded;
  ASSERT_TRUE(read<msgpack::Reader<>>(decoded, encoded).is_ok());
  ASSERT_EQ(decoded.value().size(), 2u);
  EXPECT_EQ(decoded.value().entries()[0].first.entries(),
            objects.value().entries()[0].first.entries());
  EXPECT_EQ(decoded.value().entries()[1].first.entries(),
            objects.value().entries()[1].first.entries());
}

template <class W, class R>
void roundtrip(const Document& original) {
  const auto encoded = write<W>(original);
  Document decoded;
  const auto error = read<R>(decoded, encoded);
  ASSERT_TRUE(error.is_ok()) << error.detail;
  EXPECT_EQ(*decoded.value().title, "hello\nworld");
  EXPECT_EQ(*decoded.value().matrix,
            (std::vector<std::vector<int>>{{1, 2}, {}, {3}}));
  EXPECT_EQ(*decoded.value().child->n, 7);
  EXPECT_EQ(*decoded.value().note, "note");
  const auto json = write<json::CompactWriter<>>(decoded);
  Document converted;
  ASSERT_TRUE(read<json::SimpleReader>(converted, json).is_ok());
  EXPECT_EQ(*converted.value().title, "hello\nworld");
}

TEST(TypeContainers, SameAndCrossFormatNestedRoundTrips) {
  Document original;
  *original.value().title = "hello\nworld";
  *original.value().matrix = {{1, 2}, {}, {3}};
  *original.value().child->n = 7;
  *original.value().note = "note";
  roundtrip<json::CompactWriter<>, json::SimpleReader>(original);
  roundtrip<bson::Writer<>, bson::Reader<>>(original);
  roundtrip<msgpack::Writer<>, msgpack::Reader<>>(original);
  roundtrip<toml::Writer<>, toml::Reader<>>(original);
}

TEST(TypeContainers, OrdinarySchemaResolvesEscapedTomlKeys) {
  struct S {
    Entry<Key<"x">, t::Int<int>> x;
  };

  ObjectValue<S> value;
  ASSERT_TRUE(read<toml::Reader<>>(value, "\"\\u0078\"=42").is_ok());
  EXPECT_EQ(*value.value().x, 42);
  EXPECT_EQ(write<json::CompactWriter<>>(value), R"({"x":42})");
}

TEST(TypeContainers, CodecRootAndKeyRestrictionsApply) {
  cursor_test::List<t::Int<int>> array;
  array.value() = {1, 2};
  Error error;
  (void)write<bson::Writer<>>(array, &error);
  EXPECT_FALSE(error.is_ok());
  (void)write<toml::Writer<>>(array, &error);
  EXPECT_FALSE(error.is_ok());
  t::Mapping<t::Int<int>, cursor_test::Text> map;
  map.value().entries() = {{1, "x"}};
  (void)write<json::CompactWriter<>>(map, &error);
  EXPECT_FALSE(error.is_ok());
  (void)write<bson::Writer<>>(map, &error);
  EXPECT_FALSE(error.is_ok());
  (void)write<toml::Writer<>>(map, &error);
  EXPECT_FALSE(error.is_ok());
  auto encoded = write<msgpack::Writer<>>(map);
  decltype(map) decoded;
  ASSERT_TRUE(read<msgpack::Reader<>>(decoded, encoded).is_ok());
  EXPECT_EQ(decoded.value().entries(), map.value().entries());
}

TEST(TypeContainers, BoolVectorProxiesEncodeAndCompare) {
  cursor_test::List<t::Bool> array;
  array.value() = {true, false, true};
  EXPECT_EQ(write<json::CompactWriter<>>(array), "[true,false,true]");
  const auto encoded = write<msgpack::Writer<>>(array);
  decltype(array) decoded;
  ASSERT_TRUE(read<msgpack::Reader<>>(decoded, encoded).is_ok());
  EXPECT_EQ(decoded.value(), array.value());
  t::Mapping<t::Bool, t::Bool> map;
  map.value().entries() = {{true, false}, {false, true}};
  const auto mapping = write<msgpack::Writer<>>(map);
  decltype(map) decoded_map;
  ASSERT_TRUE(read<msgpack::Reader<>>(decoded_map, mapping).is_ok());
  EXPECT_EQ(decoded_map.value().entries(), map.value().entries());
  const std::string duplicate("\x82\xc3\xc2\xc3\xc3", 5);
  ASSERT_FALSE(read<msgpack::Reader<>>(decoded_map, duplicate));
  EXPECT_EQ(decoded_map->entries(),
            (std::vector<std::pair<bool, bool>>{{true, false}, {true, true}}));
  map.value().entries()[1].first = true;
  EXPECT_EQ(write<msgpack::Writer<>>(map), duplicate);
}

TEST(TypeContainers, ReaderOnlyNestedElementsCannotDisappearDuringEncoding) {
  using ReaderOnly =
      Elem<scan::scalar | decode::integer<int> | store::assign, noop_encoder>;
  cursor_test::List<ReaderOnly> array;
  array.value() = {42};
  Error error;
  (void)write<msgpack::Writer<>>(array, &error);
  EXPECT_EQ(error.code, EC::unsupported_type);
  t::Mapping<cursor_test::Text, ReaderOnly> map;
  map.value().entries() = {{"x", 42}};
  (void)write<msgpack::Writer<>>(map, &error);
  EXPECT_EQ(error.code, EC::unsupported_type);

  struct S {
    Entry<Key<"x">, ReaderOnly> x;
  };

  ObjectValue<S> object;
  *object.value().x = 42;
  (void)write<msgpack::Writer<>>(object, &error);
  EXPECT_EQ(error.code, EC::unsupported_type);
}

TEST(TypeContainers, ValidationFailuresCannotBecomeDefaultValues) {
  using One = Elem<scan::scalar | decode::integer<int> | validate::match<1> |
                       store::assign,
                   encode::value>;
  cursor_test::List<One> array;
  EXPECT_TRUE(read<json::SimpleReader>(array, "[1,1]").is_ok());
  EXPECT_EQ(array.value(), (std::vector<int>{1, 1}));
  EXPECT_EQ(read<json::SimpleReader>(array, "[1,2]").code, EC::invalid_choice);
  t::Mapping<cursor_test::Text, One> map;
  EXPECT_EQ(read<json::SimpleReader>(map, R"({"x":2})").code,
            EC::invalid_choice);

  struct S {
    hosq::Optional<"x", One> x;
  };

  ObjectValue<S> object;
  EXPECT_TRUE(read<json::SimpleReader>(object, "{}").is_ok());
  EXPECT_EQ(read<json::SimpleReader>(object, R"({"x":2})").code,
            EC::invalid_choice);
}

TEST(TypeContainers, MappingStorageSupportsValueEncoderAcrossFormats) {
  using Custom =
      Elem<decode::mapping<cursor_test::Text, t::Int64> | store::assign,
           encode::value>;
  Custom root;
  ASSERT_TRUE(read<json::SimpleReader>(root, R"({"x":42,"y":43})").is_ok());
  Custom round;
  ASSERT_TRUE(
      read<msgpack::Reader<>>(round, write<msgpack::Writer<>>(root)).is_ok());
  EXPECT_EQ(write<json::CompactWriter<>>(round), R"({"x":42,"y":43})");
}

}  // namespace
