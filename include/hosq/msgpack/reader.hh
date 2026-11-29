#pragma once

#include <algorithm>
#include <unordered_set>

#include "hosq/captured_value.hh"
#include "hosq/detail/native_reader.hh"
#include "hosq/extended_value_types.hh"

namespace hosq::msgpack {
// All map key types remain traversable for decode::skip. Constant object
// schemas require string keys. Binary and extension values are opaque scalars.
template <std::size_t MaxDepth = 64>
class Reader : public ReaderBase<Reader<MaxDepth>>,
               public detail::NativeReaderAccess {
 public:
  using detail::NativeReaderAccess::read_semantic;
  auto read_semantic(const state_type& s, InstantValue& output) const -> bool {
    output = {};
    if (!extension_token(s)) return false;
    const auto raw = s.input.substr(s.token.offset, s.token.length);
    if (static_cast<unsigned char>(raw.front()) != 0xff) {
      detail::report_reader_error(*this, s,
                                  {ErrorCode::type_mismatch, s.token.offset,
                                   "expected MessagePack timestamp extension"});
      return false;
    }
    const auto payload = raw.substr(1);
    auto uint_at = [&](std::size_t offset, unsigned count) {
      std::uint64_t result = 0;
      for (unsigned i = 0; i < count; ++i)
        result = (result << 8) | static_cast<unsigned char>(payload[offset + i]);
      return result;
    };
    InstantValue result;
    switch (payload.size()) {
      case 4:
        result.seconds = static_cast<std::int64_t>(uint_at(0, 4));
        break;
      case 8: {
        const auto packed = uint_at(0, 8);
        result.nanoseconds = static_cast<std::uint32_t>(packed >> 34);
        result.seconds = static_cast<std::int64_t>(packed & 0x3ffffffffULL);
        break;
      }
      case 12:
        result.nanoseconds = static_cast<std::uint32_t>(uint_at(0, 4));
        result.seconds = std::bit_cast<std::int64_t>(uint_at(4, 8));
        break;
      default:
        detail::report_reader_error(
            *this, s,
            {ErrorCode::invalid_length, s.token.offset,
             "MessagePack timestamp requires 4, 8, or 12 bytes"});
        return false;
    }
    if (result.nanoseconds >= 1000000000) {
      detail::report_reader_error(
          *this, s,
          {ErrorCode::out_of_range, s.token.offset,
           "MessagePack timestamp nanoseconds exceed 999999999"});
      return false;
    }
    output = result;
    return true;
  }
  auto read_semantic(const state_type& s, ExtensionValue& output) const -> bool {
    output = {};
    if (!extension_token(s)) return false;
    const auto raw = s.input.substr(s.token.offset, s.token.length);
    if (static_cast<unsigned char>(raw.front()) == 0xff) {
      InstantValue timestamp;
      if (!read_semantic(s, timestamp)) return false;
    }
    output.type =
        std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(raw.front()));
    output.payload.reserve(raw.size() - 1);
    for (unsigned char byte : raw.substr(1))
      output.payload.push_back(static_cast<std::byte>(byte));
    return true;
  }
  auto next_token_impl(state_type& s) const -> bool {
    using C = detail::NativeContext;
    if (s.failure) return false;
    if (!s.frames.empty() && s.frames.back().remaining == 0) {
      const auto end = s.frames.back().end;
      s.frames.pop_back();
      s.token = {s.pos, 0, end, 0};
      return true;
    }
    if (s.started && s.frames.empty()) {
      if (s.pos != s.input.size())
        return fail(s, ErrorCode::trailing_data, "data after MessagePack root");
      s.token = {s.pos, 0, TokenType::End, 0};
      return true;
    }
    if (!need(s, 1, s.input.size())) return false;
    const auto start = s.pos;
    const unsigned m = static_cast<unsigned char>(s.input[s.pos++]);
    if (!s.frames.empty()) --s.frames.back().remaining;
    s.started = true;
    s.scalar = {};
    auto count = [&](unsigned n, std::uint64_t& result) {
      if (!need(s, n, s.input.size())) return false;
      result = uint_bytes(s, n);
      return true;
    };
    auto payload = [&](std::uint64_t n, C context) {
      if (n > std::numeric_limits<std::size_t>::max())
        return fail(s, ErrorCode::invalid_length,
                    "MessagePack payload exceeds address space");
      if (!need(s, static_cast<std::size_t>(n), s.input.size())) return false;
      const auto offset = s.pos;
      s.pos += static_cast<std::size_t>(n);
      scalar_token(s, offset, context);
      return true;
    };
    auto container = [&](std::uint64_t n, bool map) {
      if (s.frames.size() >= MaxDepth)
        return fail(s, ErrorCode::depth_limit_exceeded,
                    "MessagePack container depth");
      s.frames.push_back(
          {map ? TokenType::ObjectEnd : TokenType::ArrayEnd, map ? n * 2 : n});
      s.token = {start, s.pos - start,
                 map ? TokenType::ObjectBegin : TokenType::ArrayBegin, 0};
      return true;
    };
    if (m <= 0x7f) {
      s.scalar = std::uint64_t{m};
      scalar_token(s, start, C::number);
      return true;
    }
    if (m >= 0xe0) {
      s.scalar = signed_bits(m, 1);
      scalar_token(s, start, C::number);
      return true;
    }
    if (m >= 0xa0 && m <= 0xbf) return payload(m & 31, C::string);
    if (m >= 0x90 && m <= 0x9f) return container(m & 15, false);
    if (m >= 0x80 && m <= 0x8f) return container(m & 15, true);
    std::uint64_t n = 0;
    if (m == 0xc0) {
      scalar_token(s, start, C::null);
      return true;
    }
    if (m == 0xc2 || m == 0xc3) {
      s.scalar = m == 0xc3;
      scalar_token(s, start, C::boolean);
      return true;
    }
    if (m >= 0xcc && m <= 0xd3) {
      const bool sign = m >= 0xd0;
      const unsigned width = 1u << (m - (sign ? 0xd0 : 0xcc));
      if (!count(width, n)) return false;
      if (sign)
        s.scalar = signed_bits(n, width);
      else
        s.scalar = n;
      scalar_token(s, start, C::number);
      return true;
    }
    if (m == 0xca || m == 0xcb) {
      if (!count(m == 0xca ? 4 : 8, n)) return false;
      s.scalar = m == 0xca ? static_cast<double>(std::bit_cast<float>(
                                 static_cast<std::uint32_t>(n)))
                           : std::bit_cast<double>(n);
      scalar_token(s, start, C::number);
      return true;
    }
    if (m >= 0xd9 && m <= 0xdb) {
      if (!count(1u << (m - 0xd9), n)) return false;
      return payload(n, C::string);
    }
    if (m >= 0xc4 && m <= 0xc6) {
      if (!count(1u << (m - 0xc4), n)) return false;
      return payload(n, C::binary);
    }
    if (m >= 0xdc && m <= 0xdf) {
      if (!count((m & 1) ? 4 : 2, n)) return false;
      return container(n, m >= 0xde);
    }
    if ((m >= 0xc7 && m <= 0xc9) || (m >= 0xd4 && m <= 0xd8)) {
      if (m <= 0xc9) {
        if (!count(1u << (m - 0xc7), n)) return false;
      } else
        n = std::uint64_t{1} << (m - 0xd4);
      // Include the signed extension type byte in the opaque token.
      return payload(n + 1, C::extension);
    }
    return fail(s, ErrorCode::invalid_type_marker,
                "reserved MessagePack marker");
  }

 private:
  auto extension_token(const state_type& s) const -> bool {
    if (s.failure) return false;
    if (s.token.type != TokenType::Scalar ||
        s.token.context !=
            static_cast<std::uint8_t>(detail::NativeContext::extension)) {
      detail::report_reader_error(*this, s,
                                  {ErrorCode::type_mismatch, s.token.offset,
                                   "expected MessagePack extension"});
      return false;
    }
    if (s.token.length == 0 || s.token.offset > s.input.size() ||
        s.token.length > s.input.size() - s.token.offset) {
      detail::report_reader_error(
          *this, s,
          {ErrorCode::invalid_length, s.token.offset,
           "MessagePack extension token requires an in-bounds type byte"});
      return false;
    }
    return true;
  }
};
}  // namespace hosq::msgpack

namespace hosq {
template <std::size_t N>
struct ReaderTraits<msgpack::Reader<N>> {
  static constexpr Format format = Format::msgpack;
  static constexpr bool is_binary_format = true;
};
namespace ext {
template <std::size_t N>
struct DecodeNumber<msgpack::Reader<N>> : detail::NativeDecodeNumber {};
template <std::size_t N>
struct DecodeNumberInto<msgpack::Reader<N>> : detail::NativeDecodeNumberInto {};
template <std::size_t N>
struct DecodeBoolean<msgpack::Reader<N>> : detail::NativeDecodeBoolean {};
template <std::size_t N>
struct DecodeStringView<msgpack::Reader<N>> : detail::NativeDecodeStringView {};
}  // namespace ext
static_assert(ReaderConcept<msgpack::Reader<>>);
}  // namespace hosq

namespace hosq::ext {
template <std::size_t D>
struct ReadMemberValue<msgpack::Reader<D>> {
  using R = msgpack::Reader<D>;
  static auto read(R& reader, typename R::state_type& state,
                   CapturedValue* output) -> bool {
    const auto start = state.pos;
    if (!reader.next_token(state)) return false;
    std::size_t depth = 0;
    if (!validate(reader, state, 0, depth, nullptr)) return false;
    if (output)
      *output = CapturedValue(
          Format::msgpack,
          std::string(state.input.substr(start, state.pos - start)), depth);
    return true;
  }

 private:
  // Only keys need an equality representation. Scalar widths normalize to their
  // semantic values; arrays preserve order and maps sort their framed pairs.
  static auto append_part(std::string& out, std::string_view part) -> void {
    out += std::to_string(part.size());
    out += ':';
    out += part;
  }

  static auto scalar(R& reader, typename R::state_type& state, std::string* key)
      -> bool {
    using C = detail::NativeContext;
    const auto kind = static_cast<C>(state.token.context);
    const auto bytes =
        state.input.substr(state.token.offset, state.token.length);
    if (kind == C::string) {
      const auto invalid = detail::invalid_utf8_offset(bytes);
      if (invalid != bytes.size()) {
        detail::report_reader_error(
            reader, state,
            {ErrorCode::invalid_utf8, state.token.offset + invalid,
             "invalid MessagePack string"});
        return false;
      }
    }
    InstantValue timestamp;
    const bool is_timestamp = kind == C::extension &&
                              static_cast<unsigned char>(bytes.front()) == 0xff;
    if (is_timestamp && !reader.read_semantic(state, timestamp)) return false;
    if (!key) return true;
    *key += static_cast<char>(kind);
    if (kind == C::number) {
      std::visit(
          [&](auto value) {
            using V = decltype(value);
            if constexpr (std::same_as<V, double>) {
              if (std::isnan(value)) {
                // Each NaN compares unequal, including NaNs inside composite
                // keys.
                *key += 'n';
                *key += std::to_string(state.token.offset);
              } else {
                *key += 'f';
                *key += std::to_string(
                    std::bit_cast<std::uint64_t>(value == 0 ? 0.0 : value));
              }
            } else if constexpr (std::same_as<V, std::int64_t> ||
                                 std::same_as<V, std::uint64_t>) {
              *key += std::to_string(value);
            }
          },
          state.scalar);
    } else if (is_timestamp) {
      *key += bytes.front();
      *key += std::to_string(timestamp.seconds);
      *key += ':';
      *key += std::to_string(timestamp.nanoseconds);
    } else {
      // String/binary payloads, boolean/nil markers, and extensions (tag +
      // bytes).
      key->append(bytes);
    }
    return true;
  }

  static auto validate(R& reader, typename R::state_type& state,
                       std::size_t enclosing, std::size_t& peak,
                       std::string* key) -> bool {
    if (state.token.type == TokenType::Scalar) return scalar(reader, state, key);
    peak = std::max(peak, enclosing + 1);
    const bool map = state.token.type == TokenType::ObjectBegin;
    const auto end = map ? TokenType::ObjectEnd : TokenType::ArrayEnd;
    std::unordered_set<std::string> names;
    std::vector<std::string> pairs;
    if (key) *key += static_cast<char>(map ? 0x80 : 0x90);
    while (reader.next_token(state)) {
      if (state.token.type == end) {
        if (map && key) {
          std::sort(pairs.begin(), pairs.end());
          for (const auto& pair : pairs) append_part(*key, pair);
        }
        return true;
      }
      std::string pair;
      if (map) {
        std::string name;
        const auto offset = state.token.offset;
        if (!validate(reader, state, enclosing + 1, peak, &name)) return false;
        if (key) append_part(pair, name);
        if (!names.insert(std::move(name)).second) {
          detail::report_reader_error(reader, state,
                                      {ErrorCode::duplicate_member, offset,
                                       "duplicate MessagePack map key"});
          return false;
        }
        if (!reader.next_token(state)) return false;
      }
      std::string item;
      if (!validate(reader, state, enclosing + 1, peak, key ? &item : nullptr))
        return false;
      if (key) {
        if (map) {
          append_part(pair, item);
          pairs.push_back(std::move(pair));
        } else
          append_part(*key, item);
      }
    }
    return false;
  }
};
}  // namespace hosq::ext
