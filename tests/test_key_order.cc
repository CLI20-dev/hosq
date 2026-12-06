#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/cbor/reader.hh"
#include "hosq/cbor/writer.hh"
#include "hosq/flexbuffers/reader.hh"
#include "hosq/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/reader.hh"
#include "hosq/json/simple_reader.hh"
#include "hosq/json/writer.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"
#include "hosq/toml/reader.hh"
#include "hosq/toml/writer.hh"
#include "hosq/yaml/reader.hh"
#include "hosq/yaml/writer.hh"

namespace {
namespace t = hosq::types;
using hosq::ErrorCode;

struct Record {
  t::String<"name"> name;
  t::Int64<"id"> id;
  t::String<"note", t::allow_missing> note;
};

struct Fixed {
  static constexpr auto key_order = hosq::key_order::fixed;
  t::Int64<"id"> id;
  t::String<"name"> name;
};

struct ReverseFixed {
  static constexpr auto key_order = hosq::key_order::fixed;
  t::String<"name"> name;
  t::Int64<"id"> id;
};

struct FixedWithOptional {
  static constexpr auto key_order = hosq::key_order::fixed;
  t::Int64<"id"> id;
  t::String<"note", t::allow_missing> note;
  t::String<"name"> name;
};

template <class R, class W>
void CheckObjectContract() {
  Fixed source;
  *source.id = 4;
  *source.name = "Tokyo";
  std::string wire;
  W writer(wire);
  ASSERT_TRUE(hosq::encode_into(source, writer)) << writer.error().detail;

  Record unordered;
  const auto read = hosq::parse<R>(unordered, wire);
  ASSERT_FALSE(read) << read.detail;
  EXPECT_EQ(*unordered.id, 4);
  EXPECT_EQ(*unordered.name, "Tokyo");
  EXPECT_FALSE(unordered.note->has_value());

  struct OptionalMiddle {
    t::Int64<"id"> id;
    t::String<"note", t::allow_missing> note;
    t::String<"name"> name;
  } prefix;
  // The input matches the initial field, then skips the optional field.
  // Resuming dispatch must not read id a second time (store::once).
  const auto prefix_read = hosq::parse<R>(prefix, wire);
  ASSERT_FALSE(prefix_read) << prefix_read.detail;
  EXPECT_EQ(*prefix.id, 4);
  EXPECT_EQ(*prefix.name, "Tokyo");
  EXPECT_FALSE(prefix.note->has_value());

  Fixed fixed;
  const auto read_fixed = hosq::parse<R>(fixed, wire);
  ASSERT_FALSE(read_fixed) << read_fixed.detail;
  ReverseFixed wrong_order;
  EXPECT_TRUE(hosq::parse<R>(wrong_order, wire));

  struct Partial {
    t::String<"name"> name;
  } partial;
  *partial.name = "Kyoto";
  std::string partial_wire;
  W partial_writer(partial_wire);
  ASSERT_TRUE(hosq::encode_into(partial, partial_writer));
  // Old destination values are not evidence that a required key was present.
  Record reused;
  *reused.id = 99;
  const auto missing = hosq::parse<R>(reused, partial_wire);
  EXPECT_EQ(missing.code, ErrorCode::missing_required) << missing.detail;
  EXPECT_EQ(missing.detail, "missing required object member: id");

  struct Legacy {
    t::Try<t::Int64<"id">> id;
    t::Try<t::String<"name">> name;
  } legacy;
  const auto legacy_read = hosq::parse<R>(legacy, partial_wire);
  EXPECT_FALSE(legacy_read) << legacy_read.detail;
  EXPECT_FALSE(legacy.id->has_value());
}

TEST(KeyOrder, Json) {
  CheckObjectContract<hosq::json::Reader<>, hosq::json::Writer<>>();
  CheckObjectContract<hosq::json::SimpleReader, hosq::json::Writer<>>();
}
TEST(KeyOrder, Bson) {
  CheckObjectContract<hosq::bson::Reader<>, hosq::bson::Writer<>>();
}
TEST(KeyOrder, Cbor) {
  CheckObjectContract<hosq::cbor::Reader<>, hosq::cbor::Writer<>>();
}
TEST(KeyOrder, MessagePack) {
  CheckObjectContract<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>>();
}
TEST(KeyOrder, FlexBuffers) {
  CheckObjectContract<hosq::flexbuffers::Reader<>,
                      hosq::flexbuffers::Writer<>>();
}
TEST(KeyOrder, Toml) {
  CheckObjectContract<hosq::toml::Reader<>, hosq::toml::Writer<>>();
}
TEST(KeyOrder, Yaml) {
  CheckObjectContract<hosq::yaml::Reader<>, hosq::yaml::Writer<>>();
}

TEST(KeyOrder, OptionalAndEscapedAliases) {
  using Reader = hosq::json::Reader<>;
  FixedWithOptional absent;
  EXPECT_FALSE(hosq::parse<Reader>(absent, R"({"id":5,"name":"N"})"));
  FixedWithOptional present;
  EXPECT_FALSE(
      hosq::parse<Reader>(present, R"({"id":5,"note":"detail","name":"N"})"));
  FixedWithOptional misplaced;
  EXPECT_TRUE(
      hosq::parse<Reader>(misplaced, R"({"id":5,"name":"N","note":"detail"})"));

  struct Aliased {
    t::Int64<"id", t::alias<"i">> id;
    t::String<"name"> name;
    t::Bool<"quiet", t::allow_missing> quiet;
  } aliased;
  EXPECT_FALSE(hosq::parse<Reader>(aliased, R"({"name":"N","\u0069":5})"));
  EXPECT_EQ(*aliased.id, 5);
  Record fallback;
  EXPECT_FALSE(hosq::parse<Reader>(fallback, R"({"name":"N","\u0069d":5})"));
  EXPECT_EQ(*fallback.id, 5);
  Record unknown;
  EXPECT_EQ(
      hosq::parse<Reader>(unknown, R"({"name":"N","id":5,"extra":0})").code,
      ErrorCode::unknown_member);
}
TEST(KeyOrder, TomlInlineRowPrefixKeepsEscapesAndRequiredKeys) {
  struct Row {
    t::Int64<"id"> id;
    t::String<"name"> name;
    t::Bool<"active"> active;
  };
  struct Table {
    t::Array<"records", hosq::Elem<hosq::scan::object | hosq::decode::to<Row> |
                                       hosq::store::assign,
                                   hosq::encode::value>>
        records;
  };
  using Reader = hosq::toml::Reader<>;
  Table p;
  const auto error = hosq::parse<Reader>(
      p, R"(records = [{id = 5, name = "京都\t東京", active = true},
                        {id = 6, active = false, name = "大阪"}])");
  ASSERT_FALSE(error) << error.detail;
  const auto& rows = p.records->value();
  ASSERT_EQ(rows.size(), 2U);
  EXPECT_EQ(*rows[0].id, 5);
  EXPECT_EQ(*rows[0].name, "京都\t東京");
  EXPECT_EQ(*rows[1].id, 6);
  EXPECT_EQ(*rows[1].name, "大阪");

  Table missing;
  EXPECT_EQ(
      hosq::parse<Reader>(missing, R"(records = [{id = 5, active = true}])")
          .code,
      ErrorCode::missing_required);
}
}  // namespace
