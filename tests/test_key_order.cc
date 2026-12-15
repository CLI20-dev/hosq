#include <gtest/gtest.h>

#include <concepts>
#include <cstdint>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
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
namespace t = hosq::types;
using hosq::ErrorCode;

// The shared writer traversal must preserve each format's key and null rules.
struct EscapedKey {
  hosq::Field<"a\"b", t::String> text;
};

struct NullMember {
  hosq::Field<"item", t::Null> item;
};

static_assert(!hosq::json::fast_doc_detail::DirectObject::accepts<EscapedKey>());
static_assert(!hosq::toml::fast_doc_detail::DirectObject::accepts<EscapedKey>());
static_assert(
    hosq::msgpack::fast_doc_detail::DirectObject::accepts<EscapedKey>());
static_assert(hosq::cbor::fast_doc_detail::DirectObject::accepts<EscapedKey>());
static_assert(hosq::json::fast_doc_detail::DirectObject::accepts<NullMember>());
static_assert(!hosq::toml::fast_doc_detail::DirectObject::accepts<NullMember>());

struct Record {
  hosq::Field<"name", cursor_test::Text> name;
  hosq::Field<"id", t::Int64> id;
  hosq::Default<"note", cursor_test::Text> note{""};
};

struct IdThenName {
  hosq::Field<"id", t::Int64> id;
  hosq::Field<"name", cursor_test::Text> name;
};

struct OptionalMiddle {
  hosq::Field<"id", t::Int64> id;
  hosq::Default<"note", cursor_test::Text> note{""};
  hosq::Field<"name", cursor_test::Text> name;
};

template <class R, class W>
void check_object_contract() {
  IdThenName source;
  *source.id = 4;
  *source.name = "Tokyo";
  std::string wire;
  const auto writer_error = hosq::dump<W>(source, wire);
  ASSERT_FALSE(writer_error) << writer_error.detail;

  struct Nested {
    hosq::Field<"config", IdThenName> config;
  };

  Nested nested;
  *nested.config = source;
  std::string nested_wire;
  ASSERT_FALSE(hosq::dump<W>(nested, nested_wire));
  Nested round_trip;
  ASSERT_FALSE(hosq::detail::parse_value<R>(round_trip, nested_wire));
  EXPECT_EQ(*round_trip.config.id, 4);
  EXPECT_EQ(*round_trip.config.name, "Tokyo");

  Record unordered;
  const auto read = hosq::detail::parse_value<R>(unordered, wire);
  ASSERT_FALSE(read) << read.detail;
  EXPECT_EQ(*unordered.id, 4);
  EXPECT_EQ(*unordered.name, "Tokyo");
  EXPECT_TRUE(unordered.note->empty());

  OptionalMiddle prefix;
  // The input matches the initial field, then skips the optional field.
  // Resuming dispatch must not read id a second time (store::once).
  const auto prefix_read = hosq::detail::parse_value<R>(prefix, wire);
  ASSERT_FALSE(prefix_read) << prefix_read.detail;
  EXPECT_EQ(*prefix.id, 4);
  EXPECT_EQ(*prefix.name, "Tokyo");
  EXPECT_TRUE(prefix.note->empty());

  IdThenName same_schema;
  const auto read_same = hosq::detail::parse_value<R>(same_schema, wire);
  ASSERT_FALSE(read_same) << read_same.detail;
  EXPECT_EQ(*same_schema.id, 4);
  EXPECT_EQ(*same_schema.name, "Tokyo");

  struct Partial {
    hosq::Field<"name", cursor_test::Text> name;
  } partial;

  *partial.name = "Kyoto";
  std::string partial_wire;
  ASSERT_FALSE(hosq::dump<W>(partial, partial_wire));
  // Old destination values are not evidence that a required key was present.
  Record reused;
  *reused.id = 99;
  const auto missing = hosq::detail::parse_value<R>(reused, partial_wire);
  EXPECT_EQ(missing.code, ErrorCode::missing_required) << missing.detail;
  EXPECT_EQ(missing.detail, "missing required object member: id");
}

TEST(KeyOrder, Json) {
  check_object_contract<hosq::json::Reader<>, hosq::json::Writer<>>();
  check_object_contract<hosq::json::SimpleReader, hosq::json::Writer<>>();
}

TEST(KeyOrder, Bson) {
  check_object_contract<hosq::bson::Reader<>, hosq::bson::Writer<>>();
}

TEST(KeyOrder, Cbor) {
  check_object_contract<hosq::cbor::Reader<>, hosq::cbor::Writer<>>();
}

TEST(KeyOrder, MessagePack) {
  check_object_contract<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>>();
}

TEST(KeyOrder, FlexBuffers) {
  check_object_contract<hosq::flexbuffers::Reader<>,
                        hosq::flexbuffers::Writer<>>();
}

TEST(KeyOrder, Toml) {
  check_object_contract<hosq::toml::Reader<>, hosq::toml::Writer<>>();
}

TEST(KeyOrder, Yaml) {
  check_object_contract<hosq::yaml::Reader<>, hosq::yaml::Writer<>>();
}

TEST(KeyOrder, OptionalAndEscapedAliases) {
  using Reader = hosq::json::Reader<>;
  OptionalMiddle absent;
  ASSERT_FALSE(
      hosq::detail::parse_value<Reader>(absent, R"({"id":5,"name":"N"})"));
  EXPECT_TRUE(absent.note->empty());
  for (const auto wire : {R"({"id":5,"note":"detail","name":"N"})",
                          R"({"id":5,"name":"N","note":"detail"})"}) {
    OptionalMiddle present;
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(present, wire));
    EXPECT_EQ(*present.id, 5);
    EXPECT_EQ(*present.name, "N");
    EXPECT_EQ(*present.note, "detail");
  }

  struct Aliased {
    hosq::Field<"id", t::Int64, t::alias<"i">> id;
    hosq::Field<"name", cursor_test::Text> name;
    hosq::Optional<"quiet", t::Bool> quiet;
  } aliased;

  EXPECT_FALSE(
      hosq::detail::parse_value<Reader>(aliased, R"({"name":"N","\u0069":5})"));
  EXPECT_EQ(*aliased.id, 5);
  Record fallback;
  EXPECT_FALSE(hosq::detail::parse_value<Reader>(fallback,
                                                 R"({"name":"N","\u0069d":5})"));
  EXPECT_EQ(*fallback.id, 5);
  Record unknown;
  EXPECT_EQ(hosq::detail::parse_value<Reader>(unknown,
                                              R"({"name":"N","id":5,"extra":0})")
                .code,
            ErrorCode::unknown_member);
}

TEST(KeyOrder, TomlInlineRowPrefixKeepsEscapesAndRequiredKeys) {
  struct Row {
    hosq::Field<"id", t::Int64> id;
    hosq::Field<"name", cursor_test::Text> name;
    hosq::Field<"active", t::Bool> active;
  };

  struct Table {
    hosq::Field<
        "records",
        cursor_test::List<hosq::Elem<hosq::scan::object | hosq::decode::to<Row> |
                                         hosq::store::assign,
                                     hosq::encode::value>>>
        records;
  };

  using Reader = hosq::toml::Reader<>;
  Table p;
  const auto error = hosq::detail::parse_value<Reader>(
      p, R"(records = [{id = 5, name = "京都\t東京", active = true},
                        {id = 6, active = false, name = "大阪"}])");
  ASSERT_FALSE(error) << error.detail;
  const auto& rows = *p.records;
  ASSERT_EQ(rows.size(), 2U);
  EXPECT_EQ(*rows[0].id, 5);
  EXPECT_EQ(*rows[0].name, "京都\t東京");
  EXPECT_EQ(*rows[1].id, 6);
  EXPECT_EQ(*rows[1].name, "大阪");

  Table missing;
  EXPECT_EQ(hosq::detail::parse_value<Reader>(
                missing, R"(records = [{id = 5, active = true}])")
                .code,
            ErrorCode::missing_required);
}

// Same full-match interface as rexc::regex, without a test dependency.
struct NamePattern {
  [[nodiscard]] constexpr auto match(std::string_view key) const -> bool {
    return key.starts_with("name_") || key == "label";
  }
};

constexpr auto names = NamePattern{};

struct PatternUser {
  hosq::Field<names, t::String> name;
  hosq::Optional<"name_id", t::Int64, t::alias<"label">> id;
};

template <class R>
void check_pattern_keys() {
  for (auto wire :
       {R"({"name_id":7,"name_en":"Ada"})", R"({"name_en":"Ada","label":7})",
        R"({"n\u0061me_en":"Ada","name_id":7})"}) {
    hosq::Document<PatternUser> doc;
    doc.assign(wire);
    ASSERT_FALSE(hosq::parse<R>(doc)) << wire;
    EXPECT_EQ(hosq::key(doc->name), "name_en");
    EXPECT_EQ(*doc->name, "Ada");
    EXPECT_EQ(*doc->id, 7);
    std::string output;
    ASSERT_FALSE(hosq::dump<hosq::json::Writer<>>(*doc, output));
    EXPECT_EQ(output, R"({"name_en":"Ada","name_id":7})");
    hosq::key(doc->name) = "name_ja";
    output.clear();
    ASSERT_FALSE(hosq::dump<hosq::json::Writer<>>(*doc, output));
    EXPECT_EQ(output, R"({"name_ja":"Ada","name_id":7})");
  }
  hosq::Document<PatternUser> doc;
  doc.assign(R"({"name_en":"A","name_fr":"B"})");
  EXPECT_EQ(hosq::parse<R>(doc).code, ErrorCode::duplicate_member);
  doc.assign(R"({"name":"A"})");
  EXPECT_EQ(hosq::parse<R>(doc).code, ErrorCode::unknown_member);
  doc.assign(R"({"xyz":"A"})");
  EXPECT_EQ(hosq::parse<R>(doc).code, ErrorCode::unknown_member);
  doc.assign(R"({"name_id":1})");
  EXPECT_EQ(hosq::parse<R>(doc).code, ErrorCode::missing_required);
}

TEST(KeyOrder, PatternsFollowLiteralKeysAndAliases) {
  check_pattern_keys<hosq::json::Reader<>>();
  check_pattern_keys<
      hosq::json::Reader<hosq::json::ParseOption().check_duplication(true)>>();
}

TEST(KeyOrder, PatternInPositionalEntryTuple) {
  struct Pair {
    hosq::Entry<t::String, t::Int64> other;
    hosq::Field<names, t::String> name;
  };

  hosq::Document<Pair> doc;
  doc.assign(R"({"other":1,"name_fr":"Ada"})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  EXPECT_EQ(hosq::key(doc->name), "name_fr");
  doc.assign(R"({"other":1,"invalid":"Ada"})");
  EXPECT_EQ(hosq::parse<hosq::json::Reader<>>(doc).code,
            ErrorCode::unknown_member);
}

TEST(KeyOrder, PatternKeysSurviveLaterEscapesAndDocumentMove) {
  struct Localized {
    hosq::Field<names, t::String> name;
    hosq::Field<"note", t::String> note;
  };

  hosq::Document<Localized> doc;
  doc.assign(R"({"name_\u0065n":"A\nd","note":"other\ntext"})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  auto moved = std::move(doc);
  EXPECT_EQ(hosq::key(moved->name), "name_en");
  EXPECT_EQ(*moved->name, "A\nd");
}

TEST(KeyOrder, FirstMatchingPatternWins) {
  struct Both {
    hosq::Optional<names, t::String> a;
    hosq::Optional<names, t::String> b;
  };

  hosq::Document<Both> doc;
  doc.assign(R"({"name_fr":"Ada"})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  EXPECT_EQ(*doc->a, "Ada");
  EXPECT_EQ(hosq::key(doc->a), "name_fr");
  EXPECT_FALSE(*doc->b);
  std::string output;
  ASSERT_FALSE(hosq::dump<hosq::json::Writer<>>(*doc, output));
  EXPECT_EQ(output, R"({"name_fr":"Ada"})");
}

struct Languages {
  hosq::Field<names, t::Mapping<t::String, t::String>> translations;
  hosq::Field<"name_id", t::Int64, t::alias<"label">> id;
};

TEST(KeyOrder, CollectSiblingKeysAndWriteFlat) {
  hosq::Document<Languages> doc;
  doc.assign(R"({"name_\u0066r":"A","label":7,"name_en":"B","name_fr":"C"})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  EXPECT_EQ(*doc->id, 7);
  auto& pairs = doc->translations.entries();
  EXPECT_EQ(&pairs, &doc->translations->entries());
  ASSERT_FALSE(doc->translations.empty());
  for (auto& [key, value] : doc->translations) {
    EXPECT_TRUE(key.starts_with("name_"));
    EXPECT_FALSE(value.empty());
  }
  ASSERT_EQ(pairs.size(), 3);
  EXPECT_EQ(pairs[0].first, "name_fr");
  EXPECT_EQ(pairs[1].first, "name_en");
  EXPECT_EQ(pairs[2].second, "C");
  pairs[1].first = "name_ja";
  std::string out;
  ASSERT_FALSE(hosq::dump<hosq::json::Writer<>>(*doc, out));
  EXPECT_EQ(out, R"({"name_fr":"A","name_ja":"B","name_fr":"C","name_id":7})");
  using Strict =
      hosq::json::Reader<hosq::json::ParseOption().check_duplication(true)>;
  doc.assign(R"({"name_fr":"A","name_id":7,"name_en":"B"})");
  EXPECT_FALSE(hosq::parse<Strict>(doc));
  doc.assign(R"({"name_fr":"A","name_id":7,"name_\u0066r":"B"})");
  EXPECT_EQ(hosq::parse<Strict>(doc).code, ErrorCode::duplicate_member);
  doc.assign(R"({"name_id":7})");
  EXPECT_EQ(hosq::parse<hosq::json::Reader<>>(doc).code,
            ErrorCode::missing_required);
  doc.assign(R"({"name_id":7,"name_en":"B","name_fr":42})");
  EXPECT_EQ(hosq::parse<hosq::json::Reader<>>(doc).code,
            ErrorCode::type_mismatch);
}

TEST(KeyOrder, OptionalPatternMappingAndLiteralMapping) {
  struct Localized {
    hosq::Optional<names, t::Mapping<t::String, t::Int64>> scores;
    hosq::Field<"nested", t::Mapping<t::String, t::Int64>> nested;
  };

  hosq::Document<Localized> doc;
  for (auto wire : {R"({"name_ja":3,"name_fr":4,"nested":{"x":1}})",
                    R"({"nested":{"x":1}})"}) {
    doc.assign(wire);
    ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
    EXPECT_EQ(doc->scores.has_value(),
              std::string_view(wire).find("name_ja") != std::string_view::npos);
    std::string out;
    ASSERT_FALSE(hosq::dump<hosq::json::Writer<>>(*doc, out));
    EXPECT_EQ(out, wire);
  }
}

TEST(KeyOrder, CollectObjectValuesInsideAnArrayOfRecords) {
  struct Translation {
    hosq::Field<"text", t::String> text;
  };

  using Value = hosq::Elem<hosq::scan::object | hosq::decode::to<Translation> |
                               hosq::store::assign,
                           hosq::encode::value>;

  struct Row {
    hosq::Field<"id", t::Int64> id;
    hosq::Field<names, t::Mapping<t::String, Translation>> translations;
  };

  using Item = hosq::Elem<hosq::scan::object | hosq::decode::to<Row> |
                              hosq::store::assign,
                          hosq::encode::value>;

  static_assert(std::same_as<hosq::Field<"row", Row>, hosq::Field<"row", Item>>);
  static_assert(std::same_as<t::Array<Row>, t::Array<Item>>);
  static_assert(std::same_as<t::Mapping<t::String, Translation>,
                             t::Mapping<t::String, Value>>);

  struct Response {
    hosq::Field<"items", t::Array<Row>> items;
  };

  hosq::Document<Response> doc;
  doc.assign(
      R"({"items":[{"name_fr":{"text":"A"},"id":1,"name_en":{"text":"B"}},{"id":2,"name_ja":{"text":"C"}}]})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  ASSERT_EQ(doc->items->size(), 2);
  const auto& rows = *doc->items;
  ASSERT_EQ(rows[0].translations->size(), 2);
  ASSERT_EQ(rows[1].translations->size(), 1);
  EXPECT_EQ(rows[0].translations->entries()[1].first, "name_en");
  EXPECT_EQ(*rows[1].translations->entries()[0].second.text, "C");
  std::string bytes;
  ASSERT_FALSE(hosq::dump<hosq::msgpack::Writer<>>(*doc, bytes));
  hosq::Document<Response> copy;
  copy.assign(bytes);
  ASSERT_FALSE(hosq::parse<hosq::msgpack::Reader<>>(copy));
  ASSERT_EQ(copy->items->size(), 2);
  const auto& pairs = (*copy->items)[0].translations->entries();
  ASSERT_EQ(pairs.size(), 2);
  EXPECT_EQ(pairs[0].first, "name_fr");
  EXPECT_EQ(*pairs[1].second.text, "B");
}

template <class T>
concept HasFieldArrow = requires(T& field) { field.operator->(); };

TEST(KeyOrder, NestedSchemaNamesAndFinalStorage) {
  struct Limits {
    hosq::Field<"size", t::Int64> size;
    hosq::Field<"value", t::String> value;
    hosq::Field<"key", t::String> key;
  };

  struct Config final {
    hosq::Field<"limits", Limits> limits;
  };

  hosq::Field<"config", Config> config;
  static_assert(HasFieldArrow<decltype(config)>);
  static_assert(HasFieldArrow<const decltype(config)>);
  static_assert(!HasFieldArrow<decltype(Config::limits)>);
  static_assert(!HasFieldArrow<const decltype(Config::limits)>);
  *config->limits.size = 42;
  *config->limits.value = "answer";
  *config->limits.key = "inner";
  EXPECT_EQ(key(config->limits), "limits");
  EXPECT_EQ(hosq::key(config->limits.key), "key");
  EXPECT_EQ(config->limits.key, "inner");
  const auto& limits = config->limits;
  EXPECT_EQ(limits.size, 42);
  EXPECT_EQ(limits.value, "answer");
  EXPECT_EQ(&limits.value, &(*limits).value);
}

TEST(KeyOrder, NestedFieldSchema) {
  struct Config {
    hosq::Field<"host", t::String> host;
  };

  struct Device {
    hosq::Field<"config", Config> config;
    hosq::Optional<"backup", Config> backup;
    hosq::Default<"fallback", Config> fallback{Config{}};
  };

  hosq::Document<Device> doc;
  doc.assign(R"({"config":{"host":"edge"}})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  static_assert(sizeof(decltype(Device::config)) == sizeof(Config));
  EXPECT_EQ(&doc->config.host, &(*doc->config).host);
  EXPECT_EQ(doc->config.host, "edge");
  EXPECT_FALSE(doc->backup);
  static_assert(!HasFieldArrow<decltype(Device::fallback)>);
  static_assert(HasFieldArrow<decltype(Device::backup)>);
  EXPECT_TRUE(doc->fallback.host.empty());
  std::string json;
  ASSERT_FALSE(hosq::dump<hosq::json::Writer<>>(*doc, json));
  EXPECT_EQ(json, R"({"config":{"host":"edge"},"fallback":{"host":""}})");
  doc.assign(R"({"config":{"host":"edge"},"backup":{"host":"spare"}})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  ASSERT_TRUE(doc->backup);
  EXPECT_EQ(doc->backup->host, "spare");
  static_assert(std::same_as<decltype(doc->backup.operator->()), Config*>);
  const auto& backup = doc->backup;
  static_assert(std::same_as<decltype(backup.operator->()), const Config*>);
  *doc->backup->host = "new";
  EXPECT_EQ(backup->host, "new");
  (*doc->backup).reset();
  EXPECT_FALSE(backup);
  doc.assign(R"({"config":{}})");
  EXPECT_EQ(hosq::parse<hosq::json::Reader<>>(doc).code,
            ErrorCode::missing_required);
}

TEST(KeyOrder, DirectFieldAccessSharesExistingStorage) {
  struct Status {
    hosq::Field<"host", t::String> host;
    hosq::Field<"up", t::Bool> up;
    hosq::Default<"speed", t::Int64> speed{100};
    hosq::Field<"ids", t::Array<t::Int64>> ids;
    hosq::Optional<"managed", t::Bool> managed;
  };

  static_assert(sizeof(Status::host) == sizeof(std::string_view));
  static_assert(sizeof(Status::ids) == sizeof(std::span<const std::int64_t>));
  hosq::Document<Status> doc;
  doc.assign(R"({"host":"edge-01","up":false,"ids":[3,7],"managed":false})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  const auto& device = *doc;
  EXPECT_FALSE(device.up);
  EXPECT_TRUE(device.managed.has_value());
  EXPECT_TRUE(device.managed);
  ASSERT_TRUE((*device.managed).has_value());
  EXPECT_FALSE(**device.managed);
  EXPECT_EQ(device.speed + 1, 101);
  EXPECT_TRUE(device.host == "edge-01");
  EXPECT_TRUE("edge-01" == device.host);
  EXPECT_TRUE(device.host == device.host);
  EXPECT_EQ(device.host.substr(0, 4), "edge");
  std::string_view host = device.host;
  EXPECT_EQ(host.data(), device.host->data());
  std::ostringstream out;
  out << device.host;
  EXPECT_EQ(out.str(), host);
  std::span<const std::int64_t> ids = device.ids;
  EXPECT_EQ(ids.data(), device.ids->data());
  ASSERT_EQ(device.ids.size(), 2);
  EXPECT_EQ(device.ids[0], 3);
  std::int64_t sum = 0;
  for (auto id : device.ids) sum += id;
  EXPECT_EQ(sum, 10);
}

}  // namespace
