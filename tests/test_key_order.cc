#include <gtest/gtest.h>

#include <string>
#include <string_view>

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
  W writer(wire);
  ASSERT_FALSE(hosq::dump(source, writer)) << writer.error().detail;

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
  W partial_writer(partial_wire);
  ASSERT_FALSE(hosq::dump(partial, partial_writer));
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

}  // namespace
