#include <gtest/gtest.h>

#include <array>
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
  W writer(output);
  const bool ok = dump(value, writer).is_ok();
  if (error)
    *error = writer.error();
  else
    EXPECT_TRUE(ok) << writer.error().detail;
  return output;
}
template <class S>
using ObjectValue =
    Elem<scan::object | decode::to<S> | store::assign, encode::value>;

struct Child {
  Entry<Key<"n">, t::Int<int>> n;
};

struct Schema {
  Entry<Key<"title">, t::OwnedString> title;
  Entry<Key<"matrix">, t::Vector<t::Vector<t::Int<int>>>> matrix;
  hosq::Field<"note", t::OwnedString> note;
  Entry<Key<"child">, ObjectValue<Child>> child;
};

using Document = ObjectValue<Schema>;
static_assert(detail::ElemT<t::Vector<t::Int<int>>>);
static_assert(std::same_as<typename t::Vector<t::Int<int>>::storage_type,
                           std::vector<int>>);
static_assert(
    std::same_as<typename t::Mapping<t::OwnedString, t::Int<int>>::storage_type,
                 MappingValue<std::string, int>>);

using Pair = t::Array<t::Int32, 2>;
using Reserved = t::Vector<t::Float64, t::reserve<16>>;
using Short = t::Vector<t::Int32, t::inline_capacity<2>>;
static_assert(std::same_as<Pair::storage_type, std::array<std::int32_t, 2>>);
static_assert(std::same_as<Reserved::storage_type, std::vector<double>>);
static_assert(std::same_as<Short::storage_type, SmallVector<std::int32_t, 2>>);

struct ArrayFields {
  Field<"pair", Pair> pair;
  Field<"samples", Reserved> samples;
  Field<"scores", Short> scores;
};

TEST(TypeContainers, ArrayPoliciesKeepShapeAndCapacitySeparate) {
  auto check = []<class R>() -> auto {
    Pair p;
    EXPECT_EQ(read<R>(p, "[1]").code, EC::size_mismatch);
    EXPECT_EQ(read<R>(p, "[1,2,3]").code, EC::size_mismatch);
    ASSERT_TRUE(read<R>(p, "[1,2]").is_ok());
    EXPECT_EQ(p.value()[1], 2);
    t::Array<t::Int32, 0> none;
    EXPECT_TRUE(read<R>(none, "[]").is_ok());
    EXPECT_EQ(read<R>(none, "[1]").code, EC::size_mismatch);
    Reserved r;
    ASSERT_TRUE(read<R>(r, "[]").is_ok());
    EXPECT_TRUE(r.value().empty());
    EXPECT_GE(r.value().capacity(), 16u);
    Short s;
    EXPECT_TRUE(read<R>(s, "[1,2]").is_ok());
    EXPECT_EQ(s.value().capacity(), 2u);
    ASSERT_TRUE(read<R>(s, "[3,4,5]").is_ok());
    EXPECT_EQ(s.value().size(), 3u);
    EXPECT_EQ(s.value().back(), 5);
    EXPECT_FALSE(read<R>(s, "[1,2,]").is_ok());
  };
  check.template operator()<json::Reader<>>();
  check.template operator()<json::SimpleReader>();
}

TEST(TypeContainers, ArrayPoliciesRoundTrip) {
  ObjectValue<ArrayFields> doc;
  ASSERT_TRUE(read<json::Reader<>>(
                  doc, R"({"scores":[1,2,3],"pair":[1,2],"samples":[0.5]})")
                  .is_ok());
  EXPECT_GE(doc.value().samples->capacity(), 16u);
  auto check = [&]<class W, class R>() -> auto {
    ObjectValue<ArrayFields> decoded;
    auto wire = write<W>(doc);
    auto error = read<R>(decoded, wire);
    ASSERT_TRUE(error.is_ok()) << error.detail;
    EXPECT_EQ(*doc.value().pair, *decoded.value().pair);
    EXPECT_EQ(*doc.value().samples, *decoded.value().samples);
    EXPECT_EQ(*doc.value().scores, *decoded.value().scores);
  };
  check.template operator()<json::CompactWriter<>, json::Reader<>>();
  check.template operator()<bson::Writer<>, bson::Reader<>>();
  check.template operator()<msgpack::Writer<>, msgpack::Reader<>>();
  check.template operator()<toml::Writer<>, toml::Reader<>>();
}

TEST(TypeContainers, ProjectedArraysValidateExtentAndGrow) {
  using Rows = t::Vector<ObjectValue<ArrayFields>>;
  Rows rows;
  for (int n : {0, 1, 2, 3, 15, 16, 17, 31, 32, 33, 256}) {
    std::string values = "[";
    for (int i = 0; i < n; ++i) values += (i ? ",1" : "1");
    values += "]";
    auto src = R"([{"pair":[1,2],"samples":)" + values + R"(,"scores":)" +
               values + "}]";
    ASSERT_TRUE(read<json::Reader<>>(rows, src).is_ok());
    ASSERT_EQ(rows.value().size(), 1u);
    auto& row = rows.value().front();
    EXPECT_GE(row.samples->capacity(), 16u);
    EXPECT_EQ(row.samples->size(), static_cast<std::size_t>(n));
    EXPECT_EQ(row.scores->size(), static_cast<std::size_t>(n));
  }
  for (auto src : {R"([{"pair":[1],"samples":[],"scores":[]}])",
                   R"([{"pair":[1,2,3],"samples":[],"scores":[]}])",
                   R"([{"pair":[1,2],"samples":[1,],"scores":[]}])",
                   R"([{"scores":[1,"x"],"samples":[],"pair":[1,2]}])"}) {
    EXPECT_FALSE(read<json::Reader<>>(rows, src).is_ok());
  }
}

TEST(TypeContainers, NumericRecordRowsCommitOnlyCompleteArrays) {
  using Rows = t::Vector<ObjectValue<ArrayFields>>;
  std::string text = "[";
  for (int i = 0; i < 20; ++i) {
    if (i) text += ",";
    text += i % 2 ? R"({"pair":[-123,456],"scores":[7,8,9],"samples":[-0.25]})"
                  : R"({"samples":[],"scores":[],"pair":[0,-7654321]})";
  }
  auto check = []<class R>(std::string_view wire) -> auto {
    Rows rows;
    ASSERT_TRUE(read<R>(rows, wire).is_ok());
    ASSERT_EQ(rows.value().size(), 20u);
    for (std::size_t i = 0; i < 20; ++i) {
      const auto& row = rows.value()[i];
      EXPECT_GE(row.samples->capacity(), 16u);
      ASSERT_EQ(row.scores->size(), i % 2 ? 3u : 0u);
      EXPECT_EQ((*row.pair)[1], i % 2 ? 456 : -7654321);
      if (i % 2) EXPECT_EQ(row.scores->back(), 9);
    }
  };
  check.template operator()<json::Reader<>>(text + "]");
  check.template operator()<json::Reader<json::enable<json::check_duplication>>>(
      text + "]");
  for (auto tail :
       {R"({"pair":[1,2],"samples":[],"scores":[00]})",
        R"({"pair":[1,2],"samples":[],"scores":[-]})",
        R"({"pair":[1,2],"samples":[],"scores":[2147483648]})",
        R"({"pair":[1,2],"samples":[],"scores":[1,]})",
        R"({"pair":[1,2],"samples":[],"scores":[],"\u0070air":[3,4]})",
        R"({"pair":[1,2],"scores":[]})"}) {
    auto src = text + "," + tail + "]";
    Rows rows;
    EXPECT_FALSE(read<json::Reader<>>(rows, src).is_ok());
  }
  Rows rows;
  EXPECT_EQ(read<json::FastReader<2>>(rows, text + "]").code,
            EC::depth_limit_exceeded);
  ASSERT_TRUE(read<json::FastReader<3>>(rows, text + "]").is_ok());
}

TEST(TypeContainers, InlineArraysOwnNestedValues) {
  t::Array<t::Vector<t::OwnedString, t::inline_capacity<1>>, 2> a;
  ASSERT_TRUE(read<json::Reader<>>(a, R"([["a","b"],[]])").is_ok());
  auto b = a.value();
  a.value()[0].clear();
  EXPECT_EQ(b[0].front(), "a");
  EXPECT_EQ(b[0].back(), "b");
  b[0].pop_back();
  b[0].push_back("c");
  EXPECT_EQ(b[0][1], "c");
  t::Vector<t::Bool, t::inline_capacity<0>> flags;
  ASSERT_TRUE(read<json::Reader<>>(flags, "[true,false]").is_ok());
  EXPECT_TRUE(flags.value()[0]);
  EXPECT_FALSE(flags.value()[1]);
}

TEST(TypeContainers, DirectNumericArraysPreserveValuesAndErrors) {
  struct Input {
    Field<"values", t::Vector<t::Float64>> values;
    Field<"ids", t::Vector<t::Int64>> ids;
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
    t::Vector<t::Int32> decoded;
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
  t::Vector<t::Vector<t::Int<int>>> value;
  ASSERT_TRUE(read<json::SimpleReader>(value, "[[1,2],[],[3]]").is_ok());
  EXPECT_EQ(value.value(), (std::vector<std::vector<int>>{{1, 2}, {}, {3}}));
  ASSERT_TRUE(read<json::SimpleReader>(value, "[]").is_ok());
  EXPECT_TRUE(value.value().empty());
  for (auto input : {"{}", "null", "1", "\"text\"", "[1]"})
    EXPECT_EQ(read<json::SimpleReader>(value, input).code, EC::type_mismatch);
  t::Mapping<t::OwnedString, t::Int<int>> map;
  EXPECT_EQ(read<json::SimpleReader>(map, "[]").code, EC::type_mismatch);
}

TEST(TypeContainers, OptionalDistinguishesEmptyStringNullAndMissingStorage) {
  Elem<decode::optional<t::OwnedString> | store::assign, encode::value> value;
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
  using Messages = t::Mapping<t::OwnedString, t::OwnedString>;
  using Checked = json::Reader<json::enable<json::check_duplication>>;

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
  using Strings = t::Mapping<t::OwnedString, t::OwnedString>;
  Strings values;
  auto err = hosq::detail::parse_value<json::Reader<>>(
      values, R"({"a":"ok","a":"bad\q"})");
  EXPECT_EQ(err.code, EC::invalid_escape);
  EXPECT_EQ(err.path, (ErrorPath{PathSegment::key("a", 1)}));
}

TEST(TypeContainers, TomlInlineTablesKeepFormatLevelUniqueness) {
  struct Doc {
    Field<"messages", t::Mapping<t::OwnedString, t::OwnedString>> messages;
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
  t::Mapping<t::OwnedString, t::Int<int>> value;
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
  t::Mapping<t::Vector<t::Int<int>>, t::OwnedString> arrays;
  auto input = std::string("\x82\x91\x01\xa1", 4) + "a" +
               std::string("\x91\xcc\x01\xa1", 4) + "b";
  ASSERT_FALSE(read<msgpack::Reader<>>(arrays, input));
  ASSERT_EQ(arrays->size(), 2u);
  EXPECT_NE(arrays->entries()[0].second, arrays->entries()[1].second);
  t::Mapping<t::Mapping<t::OwnedString, t::Int<int>>, t::Int<int>> objects;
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
  t::Mapping<t::Mapping<t::OwnedString, t::Int<int>>, t::Int<int>> objects;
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
  t::Vector<t::Int<int>> array;
  array.value() = {1, 2};
  Error error;
  (void)write<bson::Writer<>>(array, &error);
  EXPECT_FALSE(error.is_ok());
  (void)write<toml::Writer<>>(array, &error);
  EXPECT_FALSE(error.is_ok());
  t::Mapping<t::Int<int>, t::OwnedString> map;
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
  t::Vector<t::Bool> array;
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
  t::Vector<ReaderOnly> array;
  array.value() = {42};
  Error error;
  (void)write<msgpack::Writer<>>(array, &error);
  EXPECT_EQ(error.code, EC::unsupported_type);
  t::Mapping<t::OwnedString, ReaderOnly> map;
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
  t::Vector<One> array;
  EXPECT_TRUE(read<json::SimpleReader>(array, "[1,1]").is_ok());
  EXPECT_EQ(array.value(), (std::vector<int>{1, 1}));
  EXPECT_EQ(read<json::SimpleReader>(array, "[1,2]").code, EC::invalid_choice);
  t::Mapping<t::OwnedString, One> map;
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
  using Custom = Elem<decode::mapping<t::OwnedString, t::Int64> | store::assign,
                      encode::value>;
  Custom root;
  ASSERT_TRUE(read<json::SimpleReader>(root, R"({"x":42,"y":43})").is_ok());
  Custom round;
  ASSERT_TRUE(
      read<msgpack::Reader<>>(round, write<msgpack::Writer<>>(root)).is_ok());
  EXPECT_EQ(write<json::CompactWriter<>>(round), R"({"x":42,"y":43})");
}

}  // namespace
