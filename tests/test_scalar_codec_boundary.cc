#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <variant>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;

// This reader's state is private and deliberately unrelated to NativeState.
// Its scalar context is also unrelated to JSON's literal/string contexts.
class OpaqueReader {
 public:
  using input_type = std::string_view;

  class state_type {
    friend class OpaqueReader;
    std::string_view payload_;
    Token cursor_{};
    bool emitted_ = false;
    mutable Error failure_ = Error::ok();

   public:
    struct Checkpoint {
      Token cursor;
      bool emitted;
    };

    auto checkpoint() const -> Checkpoint {
      return {.cursor = cursor_, .emitted = emitted_};
    }

    void rollback(Checkpoint value) {
      cursor_ = value.cursor;
      emitted_ = value.emitted;
    }
  };

  void reset(state_type& state, input_type input) {
    state = {};
    state.payload_ = input;
  }

  auto next_token(state_type& state) -> bool {
    state.cursor_ = {.offset = 0,
                     .length = state.payload_.size(),
                     .type = state.emitted_ ? TokenType::End : TokenType::Scalar,
                     .context = 217};
    state.emitted_ = true;
    return true;
  }

  [[nodiscard]] auto current_token(const state_type& state) const
      -> const Token& {
    return state.cursor_;
  }

  [[nodiscard]] auto input(const state_type& state) const -> BytesView {
    return BytesView::from_string_view(state.payload_);
  }

  [[nodiscard]] auto error(const state_type& state) const -> Error {
    return state.failure_;
  }

  void report_error(const state_type& state, Error error) const {
    if (state.failure_.is_ok()) state.failure_ = error;
  }

  auto read_semantic(const state_type& state, SemanticNumber& value) const
      -> bool {
    if (state.payload_ == "wide")
      value.value = std::numeric_limits<std::uint64_t>::max();
    else if (state.payload_ == "fraction")
      value.value = 0.1;
    else if (state.payload_ == "minus zero")
      value.value = -0.0;
    else
      value.value = std::int64_t{42};
    return true;
  }

  auto read_semantic(const state_type&, bool& value) const -> bool {
    value = true;
    return true;
  }

  auto read_semantic(const state_type&, std::nullptr_t&) const -> bool {
    return true;
  }

  auto read_string_source(const state_type& state, std::string_view& value) const
      -> bool {
    if (state.cursor_.type != TokenType::Scalar ||
        state.cursor_.context != 217) {
      report_error(state, {.code = ErrorCode::type_mismatch,
                           .offset = state.cursor_.offset,
                           .detail = "opaque reader expected a string source"});
      return false;
    }
    value = state.payload_;
    return true;
  }

  auto read_semantic(const state_type&, BytesValue& value) const -> bool {
    value.value = {std::byte{0}, std::byte{255}};
    return true;
  }
};

static_assert(ReaderConcept<OpaqueReader>);

TEST(ScalarCodecBoundary, PrivateReaderStateProvidesAllCommonScalars) {
  types::Int64 integer;
  ASSERT_TRUE(
      hosq::detail::decode_into<OpaqueReader>(integer, "answer").is_ok());
  EXPECT_EQ(integer.value(), 42);
  types::Bool boolean;
  ASSERT_TRUE(hosq::detail::decode_into<OpaqueReader>(boolean, "yes").is_ok());
  EXPECT_TRUE(boolean.value());
  types::Null null;
  EXPECT_TRUE(hosq::detail::decode_into<OpaqueReader>(null, "nothing").is_ok());
  cursor_test::Text text;
  const std::string source = "opaque\n日";
  ASSERT_TRUE(hosq::detail::decode_into<OpaqueReader>(text, source).is_ok());
  EXPECT_EQ(text.value(), source);
  types::Bytes bytes;
  ASSERT_TRUE(hosq::detail::decode_into<OpaqueReader>(bytes, "bytes").is_ok());
  EXPECT_EQ(bytes.value().value,
            (std::vector<std::byte>{std::byte{0}, std::byte{255}}));
}

TEST(ScalarCodecBoundary, CommonChecksEnforceCategoryRangeAndPrecision) {
  types::Int64 integer;
  EXPECT_EQ(hosq::detail::decode_into<OpaqueReader>(integer, "fraction").code,
            ErrorCode::type_mismatch);
  EXPECT_EQ(hosq::detail::decode_into<OpaqueReader>(integer, "wide").code,
            ErrorCode::out_of_range);
  types::Uint64 unsigned_integer;
  ASSERT_TRUE(
      hosq::detail::decode_into<OpaqueReader>(unsigned_integer, "wide").is_ok());
  EXPECT_EQ(unsigned_integer.value(), std::numeric_limits<std::uint64_t>::max());
  types::Float<float> floating;
  EXPECT_EQ(hosq::detail::decode_into<OpaqueReader>(floating, "answer").code,
            ErrorCode::type_mismatch);
  EXPECT_EQ(hosq::detail::decode_into<OpaqueReader>(floating, "fraction").code,
            ErrorCode::out_of_range);
  ASSERT_TRUE(
      hosq::detail::decode_into<OpaqueReader>(floating, "minus zero").is_ok());
  EXPECT_TRUE(std::signbit(floating.value()));
}

class CodecLessReader : public OpaqueReader {
 private:
  using OpaqueReader::read_semantic;
};

TEST(ScalarCodecBoundary, MissingCodecReportsUnsupportedWithoutGuessingSyntax) {
  types::Int64 integer;
  EXPECT_EQ(hosq::detail::decode_into<CodecLessReader>(integer, "42").code,
            ErrorCode::unsupported_type);
}

TEST(ScalarCodecBoundary, LegacyNumberStillAcceptsNativeIntegralFloats) {
  const std::string input("\xcb\x40\x45\x00\x00\x00\x00\x00\x00", 9);
  Elem<scan::scalar | decode::detail::number<int> | store::assign, noop_encoder>
      legacy;
  ASSERT_TRUE(
      hosq::detail::decode_into<msgpack::Reader<>>(legacy, input).is_ok());
  EXPECT_EQ(legacy.value(), 42);
  types::Int64 strict;
  EXPECT_EQ(hosq::detail::decode_into<msgpack::Reader<>>(strict, input).code,
            ErrorCode::type_mismatch);
}

template <class Value>
struct TextDocument {
  Entry<Key<"value">, Value> value;
};

template <class SourceReader, class SourceWriter>
void check_text_round_trips() {
  TextDocument<cursor_test::Text> original;
  *original.value = "a\n日\\z";
  std::string source;
  ASSERT_FALSE(hosq::dump<SourceWriter>(original, source));
  TextDocument<cursor_test::Text> text;
  ASSERT_TRUE(hosq::detail::decode_into<SourceReader>(text, source).is_ok());
  EXPECT_EQ(*text.value, *original.value);
  auto destination = [&]<class Reader, class Writer>() -> auto {
    std::string output;
    const auto writer_error = hosq::dump<Writer>(text, output);
    ASSERT_FALSE(writer_error) << writer_error.detail;
    TextDocument<cursor_test::Text> decoded;
    ASSERT_TRUE(hosq::detail::decode_into<Reader>(decoded, output).is_ok());
    EXPECT_EQ(*decoded.value, *original.value);
  };
  destination.template operator()<json::SimpleReader, json::CompactWriter<>>();
  destination.template operator()<toml::Reader<>, toml::Writer<>>();
  destination.template operator()<bson::Reader<>, bson::Writer<>>();
  destination.template operator()<msgpack::Reader<>, msgpack::Writer<>>();
}

TEST(ScalarCodecBoundary, TextResolvesSameAndCrossFormats) {
  check_text_round_trips<json::SimpleReader, json::CompactWriter<>>();
  check_text_round_trips<json::FastReader<>, json::CompactWriter<>>();
  check_text_round_trips<toml::Reader<>, toml::Writer<>>();
  check_text_round_trips<bson::Reader<>, bson::Writer<>>();
  check_text_round_trips<msgpack::Reader<>, msgpack::Writer<>>();
}

TEST(ScalarCodecBoundary, StrictUnsignedJsonRetainsNegativeIntegerZero) {
  types::Uint64 value;
  EXPECT_EQ(hosq::detail::decode_into<json::SimpleReader>(value, "-0").code,
            ErrorCode::out_of_range);
  EXPECT_EQ(hosq::detail::decode_into<json::FastReader<>>(value, "-0").code,
            ErrorCode::out_of_range);
}

TEST(ScalarCodecBoundary, FastIntegerShortcutPreservesJsonGrammarAndRange) {
  for (std::string_view input :
       {"0", "01", "-01", "-", "-0", "1e", "1.0", "18446744073709551615",
        "18446744073709551616", "-9223372036854775808", "-9223372036854775809",
        "\"123\""}) {
    SCOPED_TRACE(input);
    auto compare = [&]<class T>() -> auto {
      T expected, actual;
      const auto reference =
          hosq::detail::parse_value<json::SimpleReader>(expected, input);
      const auto fast =
          hosq::detail::parse_value<json::FastReader<>>(actual, input);
      EXPECT_EQ(reference.code, fast.code);
      EXPECT_EQ(reference.offset, fast.offset);
      EXPECT_EQ(reference.detail, fast.detail);
      EXPECT_EQ(*expected, *actual);
    };
    compare.template operator()<types::Int64>();
    compare.template operator()<types::Uint64>();
  }
}

}  // namespace
