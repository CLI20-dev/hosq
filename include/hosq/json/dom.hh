#pragma once

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "hosq/decoder.hh"
#include "hosq/json/detail/validated_value.hh"
#include "hosq/json/fast_reader.hh"
#include "hosq/pipeline.hh"
#include "hosq/writer_base.hh"

namespace hosq::json {

template <bool Indexed, std::size_t MaxDepth>
class BasicDom;

struct DomOptions {
  // Locate the error in the input with a separate Reader traversal.
  bool error_path = true;
  // Opt out of duplicate object key rejection for faster DOM construction.
  // When true, duplicate keys are accepted (lookup matches the first key for
  // DeferredDom and linear-searched small objects).
  bool allow_duplicate_keys = false;
};

namespace detail {
struct SourceRange {
  std::size_t offset;
  std::size_t length;
};

struct CompactRange {
  std::uint32_t offset;
  std::uint32_t length;
};

struct DomNode {
  CompactRange range{};
  std::uint32_t first = 0;
  std::uint32_t count = 0;
};

struct DomMember {
  DomNode node;
  CompactRange name;
};

inline constexpr std::size_t dom_linear_limit = 8;
inline constexpr std::size_t dom_max_input_size = (std::size_t{1} << 31) - 1;

struct DomData {
  std::string input;
  DomNode root{};
};

struct IndexedDomData : DomData {
  static constexpr std::uint32_t escaped_name_bit = std::uint32_t{1} << 31;
  std::vector<DomNode> elements;
  std::vector<DomMember> members;
  std::string names;

  auto member_name(const DomMember& member, std::string_view source) const
      -> std::string_view {
    if (member.name.length & escaped_name_bit) {
      return std::string_view(names).substr(
          member.name.offset, member.name.length & ~escaped_name_bit);
    }
    return source.substr(member.name.offset, member.name.length);
  }

  auto member_name(const DomMember& member) const -> std::string_view {
    return member_name(member, input);
  }

  template <bool AllowDuplicateKeys = false, class R>
  auto read(R& reader, typename R::state_type& state, std::size_t max_depth)
      -> bool {
    const auto source = reader.input(state).as_string_view();
    if (source.size() > dom_max_input_size) {
      ::hosq::detail::report_reader_error(
          reader, state,
          {ErrorCode::out_of_range, 0, "JSON DOM document exceeds 2 GiB"});
      return false;
    }
    // Only whole-document assignment owns the input before building the index.
    if (input.size() >= 64) {
      elements.reserve(input.size() / 32);
      members.reserve(input.size() / 32);
    }
    // Each completed container publishes one contiguous span of children.
    // Siblings at the same depth reuse their staging vector.
    std::vector<std::vector<DomMember>> pending;
    return visit_validated_value<AllowDuplicateKeys>(
        reader, state,
        [&](auto parents, ValueRange range) {
          DomNode node{{static_cast<std::uint32_t>(range.offset),
                        static_cast<std::uint32_t>(range.length)}};
          const auto depth = parents.size();
          if (depth < pending.size() && !pending[depth].empty()) {
            auto& group = pending[depth];
            node.count = static_cast<std::uint32_t>(group.size());
            if (range.type == TokenType::ArrayBegin) {
              node.first = static_cast<std::uint32_t>(elements.size());
              for (const auto& entry : group) elements.push_back(entry.node);
            } else {
              if (group.size() > dom_linear_limit)
                std::sort(group.begin(), group.end(),
                          [&](const auto& a, const auto& b) {
                            return member_name(a, source) <
                                   member_name(b, source);
                          });
              node.first = static_cast<std::uint32_t>(members.size());
              members.insert(members.end(), group.begin(), group.end());
            }
            group.clear();
          }
          if (depth) {
            if (depth > pending.size()) pending.resize(depth);
            const auto& parent = parents.back();
            CompactRange name_range{};
            if constexpr (requires {
                            parent.name_escaped;
                            parent.name_offset;
                          }) {
              if (parent.name_escaped) {
                name_range = {static_cast<std::uint32_t>(names.size()),
                              escaped_name_bit | static_cast<std::uint32_t>(
                                                     parent.name.size())};
                names.append(parent.name);
              } else {
                name_range = {static_cast<std::uint32_t>(parent.name_offset),
                              static_cast<std::uint32_t>(parent.name.size())};
              }
            } else {
              name_range = {static_cast<std::uint32_t>(names.size()),
                            escaped_name_bit |
                                static_cast<std::uint32_t>(parent.name.size())};
              names.append(parent.name);
            }
            pending[depth - 1].push_back({node, name_range});
            return;
          }
          root = node;
        },
        max_depth);
  }
};

// A preorder entry covers one source value. next is the tape position
// immediately after its subtree, including for empty containers and scalars.
struct TapeEntry {
  CompactRange range;
  std::uint32_t next;
};

struct DeferredDomData : DomData {
  static constexpr std::size_t stride = 32;
  std::vector<TapeEntry> tape;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> array_samples;

  template <bool AllowDuplicateKeys, class R>
  auto read_fast(R& reader, typename R::state_type& state, std::size_t max_depth)
      -> bool {
    constexpr auto kStrCtx = static_cast<std::uint8_t>(JsonTokenContext::string);
    constexpr auto kLitCtx =
        static_cast<std::uint8_t>(JsonTokenContext::literal);
    constexpr auto kNoneCtx = static_cast<std::uint8_t>(JsonTokenContext::none);
    const char* const begin = state.begin;
    const char* const end = state.end;
    auto fail = [&](ErrorCode code, std::size_t offset, std::string_view why) {
      ::hosq::detail::report_reader_error(reader, state, {code, offset, why});
      return false;
    };

    const Token root_tok = state.current;
    const char* p = state.pos;
    std::string scratch;

    if (root_tok.type == TokenType::Scalar) {
      const char* const content = begin + root_tok.offset;
      if (root_tok.context == kStrCtx) {
        p = content;
        std::string_view raw;
        bool plain = false;
        const auto ec = dom_scan_string(p, end, raw, plain);
        if (ec != ErrorCode::ok)
          return fail(ec,
                      ec == ErrorCode::unexpected_eof
                          ? static_cast<std::size_t>(end - begin)
                          : root_tok.offset,
                      "invalid JSON string");
        if (!plain && !string_codec::unescape_json_string(raw, scratch))
          return fail(ErrorCode::invalid_escape, root_tok.offset,
                      "invalid JSON string");
        const CompactRange r{static_cast<std::uint32_t>(root_tok.offset - 1),
                             static_cast<std::uint32_t>(raw.size() + 2)};
        tape.push_back({r, 1});
        root.range = r;
        state.current = {root_tok.offset, raw.size(), TokenType::Scalar,
                         kStrCtx};
        state.pos = p;
        return true;
      }
      if (root_tok.context == kLitCtx) {
        p = content;
        bool ok = false;
        if (p < end) {
          if (*p == '-' || (*p >= '0' && *p <= '9')) {
            ok = dom_scan_number(p, end);
          } else if (*p == 't' && end - p >= 4 &&
                     std::memcmp(p, "true", 4) == 0 &&
                     (p + 4 == end || dom_is_delim(p[4]))) {
            p += 4;
            ok = true;
          } else if (*p == 'f' && end - p >= 5 &&
                     std::memcmp(p, "false", 5) == 0 &&
                     (p + 5 == end || dom_is_delim(p[5]))) {
            p += 5;
            ok = true;
          } else if (*p == 'n' && end - p >= 4 &&
                     std::memcmp(p, "null", 4) == 0 &&
                     (p + 4 == end || dom_is_delim(p[4]))) {
            p += 4;
            ok = true;
          }
        }
        if (!ok) {
          const bool numeric =
              content < end &&
              (*content == '-' || (*content >= '0' && *content <= '9'));
          return fail(
              numeric ? ErrorCode::invalid_number : ErrorCode::invalid_token,
              root_tok.offset, "invalid JSON literal");
        }
        const auto len = static_cast<std::size_t>(p - content);
        const CompactRange r{static_cast<std::uint32_t>(root_tok.offset),
                             static_cast<std::uint32_t>(len)};
        tape.push_back({r, 1});
        root.range = r;
        state.current = {root_tok.offset, len, TokenType::Scalar, kLitCtx};
        state.pos = p;
        return true;
      }
      return fail(ErrorCode::invalid_token, root_tok.offset,
                  "invalid JSON literal");
    }

    if (root_tok.type != TokenType::ObjectBegin &&
        root_tok.type != TokenType::ArrayBegin) {
      return fail(ErrorCode::unexpected_token, root_tok.offset,
                  "expected JSON value");
    }
    max_depth = subtree_depth_limit(state, max_depth);
    if (max_depth == 0)
      return fail(ErrorCode::depth_limit_exceeded, root_tok.offset,
                  "JSON subtree container depth limit");

    struct WideKeys {
      std::deque<std::string> escaped_backing;
      std::unordered_set<std::string_view> wide;
    };
    struct Frame {
      std::uint32_t begin_offset = 0;
      std::uint32_t tape_slot = 0;
      std::uint32_t index = 0;
      bool is_object = false;
      std::uint8_t small_size = 0;
      std::array<std::string_view, 8> small{};
      std::unique_ptr<WideKeys> extra;

      HOSQ_ALWAYS_INLINE auto add_key(std::string_view text, bool escaped)
          -> bool {
        if constexpr (AllowDuplicateKeys) {
          return true;
        }
        if (small_size < 8) {
          for (std::uint8_t i = 0; i < small_size; ++i) {
            if (small[i] == text) return false;
          }
          if (escaped) {
            if (!extra) extra = std::make_unique<WideKeys>();
            text = extra->escaped_backing.emplace_back(text);
          }
          small[small_size++] = text;
          return true;
        }
        if (!extra) extra = std::make_unique<WideKeys>();
        if (extra->wide.empty()) {
          extra->wide.reserve(16);
          for (std::uint8_t i = 0; i < small_size; ++i)
            extra->wide.insert(small[i]);
        }
        if (extra->wide.find(text) != extra->wide.end()) return false;
        if (escaped) {
          text = extra->escaped_backing.emplace_back(text);
        }
        extra->wide.insert(text);
        return true;
      }

      HOSQ_ALWAYS_INLINE auto reset() noexcept -> void {
        if constexpr (!AllowDuplicateKeys) {
          small_size = 0;
          if (extra) {
            if (!extra->wide.empty()) extra->wide.clear();
            if (!extra->escaped_backing.empty()) extra->escaped_backing.clear();
          }
        }
        index = 0;
      }
    };

    constexpr std::size_t inline_capacity = 16;
    std::array<Frame, inline_capacity> inline_stack{};
    std::vector<Frame> heap_stack;
    Frame* stack_data = inline_stack.data();
    std::size_t depth = 0;

    auto push_container = [&](std::uint32_t off, bool is_obj) {
      const auto slot = static_cast<std::uint32_t>(tape.size());
      tape.emplace_back();
      if (depth < inline_capacity && heap_stack.empty()) {
        auto& f = inline_stack[depth++];
        f.begin_offset = off;
        f.tape_slot = slot;
        f.index = 0;
        f.is_object = is_obj;
        return slot;
      }
      if (heap_stack.empty()) {
        heap_stack.reserve(inline_capacity * 2);
        for (std::size_t i = 0; i < depth; ++i)
          heap_stack.push_back(std::move(inline_stack[i]));
      }
      if (depth == heap_stack.size()) heap_stack.emplace_back();
      auto& f = heap_stack[depth++];
      f.begin_offset = off;
      f.tape_slot = slot;
      f.index = 0;
      f.is_object = is_obj;
      stack_data = heap_stack.data();
      return slot;
    };

    push_container(static_cast<std::uint32_t>(root_tok.offset),
                   root_tok.type == TokenType::ObjectBegin);

    bool after_value = false;
    for (;;) {
      auto& parent = stack_data[depth - 1];
      const bool in_obj = parent.is_object;

      if (after_value) {
        if (!dom_skip_ws(p, end))
          return fail(ErrorCode::unexpected_eof,
                      static_cast<std::size_t>(p - begin),
                      "expected comma or container end");
        if (*p == ',') {
          ++p;
          after_value = false;
          if (!dom_skip_ws(p, end))
            return fail(ErrorCode::unexpected_eof,
                        static_cast<std::size_t>(p - begin),
                        "expected JSON value");
        } else if (*p == (in_obj ? '}' : ']')) {
          const auto close_off = static_cast<std::uint32_t>(p - begin);
          ++p;
          const CompactRange r{parent.begin_offset,
                               close_off + 1u - parent.begin_offset};
          const auto slot = parent.tape_slot;
          tape[slot] = {r, static_cast<std::uint32_t>(tape.size())};
          parent.reset();
          --depth;
          if (depth == 0) {
            root.range = r;
            state.pos = p;
            if (state.ctx_size > 0) --state.ctx_size;
            state.expect = decltype(state.expect)::comma_delimiter;
            state.current = {close_off, 1,
                             in_obj ? TokenType::ObjectEnd : TokenType::ArrayEnd,
                             kNoneCtx};
            return true;
          }
          auto& gp = stack_data[depth - 1];
          if (!gp.is_object && gp.index && (gp.index & (stride - 1)) == 0)
            array_samples[gp.tape_slot].push_back(slot);
          ++gp.index;
          after_value = true;
          continue;
        } else {
          return fail(ErrorCode::unexpected_token,
                      static_cast<std::size_t>(p - begin),
                      "expected comma or container end");
        }
      } else {
        if (!dom_skip_ws(p, end))
          return fail(ErrorCode::unexpected_eof,
                      static_cast<std::size_t>(p - begin),
                      "expected JSON value or container end");
        if (*p == (in_obj ? '}' : ']')) {
          const auto close_off = static_cast<std::uint32_t>(p - begin);
          ++p;
          const CompactRange r{parent.begin_offset,
                               close_off + 1u - parent.begin_offset};
          const auto slot = parent.tape_slot;
          tape[slot] = {r, static_cast<std::uint32_t>(tape.size())};
          parent.reset();
          --depth;
          if (depth == 0) {
            root.range = r;
            state.pos = p;
            if (state.ctx_size > 0) --state.ctx_size;
            state.expect = decltype(state.expect)::comma_delimiter;
            state.current = {close_off, 1,
                             in_obj ? TokenType::ObjectEnd : TokenType::ArrayEnd,
                             kNoneCtx};
            return true;
          }
          auto& gp = stack_data[depth - 1];
          if (!gp.is_object && gp.index && (gp.index & (stride - 1)) == 0)
            array_samples[gp.tape_slot].push_back(slot);
          ++gp.index;
          after_value = true;
          continue;
        }
      }

      if (in_obj) {
        if (*p != '"')
          return fail(ErrorCode::unexpected_token,
                      static_cast<std::size_t>(p - begin),
                      "expected JSON object key string");
        ++p;
        const auto key_off = static_cast<std::size_t>(p - begin);
        std::string_view raw;
        bool plain = false;
        const auto ec = dom_scan_string<true>(p, end, raw, plain);
        if (ec != ErrorCode::ok)
          return fail(ec,
                      ec == ErrorCode::unexpected_eof
                          ? static_cast<std::size_t>(end - begin)
                          : key_off,
                      "invalid JSON key string");
        std::string_view key_name = raw;
        if (!plain) {
          if (!string_codec::unescape_json_string(raw, scratch))
            return fail(ErrorCode::invalid_escape, key_off,
                        "invalid JSON key string");
          key_name = scratch;
        }
        if constexpr (!AllowDuplicateKeys) {
          if (!parent.add_key(key_name, !plain))
            return fail(ErrorCode::duplicate_member, key_off,
                        "duplicate JSON object key");
        }
        if (!dom_skip_ws(p, end))
          return fail(ErrorCode::unexpected_eof,
                      static_cast<std::size_t>(p - begin),
                      "expected ':' after object key");
        if (*p != ':')
          return fail(ErrorCode::unexpected_token,
                      static_cast<std::size_t>(p - begin),
                      "expected ':' after object key");
        ++p;
        if (!dom_skip_ws(p, end))
          return fail(ErrorCode::unexpected_eof,
                      static_cast<std::size_t>(p - begin),
                      "expected JSON value");
      }

      const char c = *p;
      if (c == '"') {
        const auto quote_off = static_cast<std::uint32_t>(p - begin);
        ++p;
        std::string_view raw;
        bool plain = false;
        const auto ec = dom_scan_string(p, end, raw, plain);
        if (ec != ErrorCode::ok)
          return fail(ec,
                      ec == ErrorCode::unexpected_eof
                          ? static_cast<std::size_t>(end - begin)
                          : quote_off + 1u,
                      "invalid JSON string");
        if (!plain && !string_codec::unescape_json_string(raw, scratch))
          return fail(ErrorCode::invalid_escape, quote_off + 1u,
                      "invalid JSON string");
        const auto slot = static_cast<std::uint32_t>(tape.size());
        tape.push_back({{quote_off, static_cast<std::uint32_t>(raw.size() + 2)},
                        slot + 1u});
        if (!in_obj && parent.index && (parent.index & (stride - 1)) == 0)
          array_samples[parent.tape_slot].push_back(slot);
        ++parent.index;
        after_value = true;
      } else if (c == '-' || (c >= '0' && c <= '9')) {
        const char* const start = p;
        const auto off = static_cast<std::uint32_t>(start - begin);
        if (!dom_scan_number(p, end))
          return fail(ErrorCode::invalid_number, off, "invalid JSON literal");
        const auto slot = static_cast<std::uint32_t>(tape.size());
        tape.push_back(
            {{off, static_cast<std::uint32_t>(p - start)}, slot + 1u});
        if (!in_obj && parent.index && (parent.index & (stride - 1)) == 0)
          array_samples[parent.tape_slot].push_back(slot);
        ++parent.index;
        after_value = true;
      } else if (c == '{' || c == '[') {
        const auto off = static_cast<std::uint32_t>(p - begin);
        if (depth >= max_depth)
          return fail(ErrorCode::depth_limit_exceeded, off,
                      "JSON subtree container depth limit");
        push_container(off, c == '{');
        ++p;
        after_value = false;
      } else if (c == 't' && end - p >= 4 && std::memcmp(p, "true", 4) == 0 &&
                 (p + 4 == end || dom_is_delim(p[4]))) {
        const auto slot = static_cast<std::uint32_t>(tape.size());
        tape.push_back({{static_cast<std::uint32_t>(p - begin), 4u}, slot + 1u});
        p += 4;
        if (!in_obj && parent.index && (parent.index & (stride - 1)) == 0)
          array_samples[parent.tape_slot].push_back(slot);
        ++parent.index;
        after_value = true;
      } else if (c == 'f' && end - p >= 5 && std::memcmp(p, "false", 5) == 0 &&
                 (p + 5 == end || dom_is_delim(p[5]))) {
        const auto slot = static_cast<std::uint32_t>(tape.size());
        tape.push_back({{static_cast<std::uint32_t>(p - begin), 5u}, slot + 1u});
        p += 5;
        if (!in_obj && parent.index && (parent.index & (stride - 1)) == 0)
          array_samples[parent.tape_slot].push_back(slot);
        ++parent.index;
        after_value = true;
      } else if (c == 'n' && end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
                 (p + 4 == end || dom_is_delim(p[4]))) {
        const auto slot = static_cast<std::uint32_t>(tape.size());
        tape.push_back({{static_cast<std::uint32_t>(p - begin), 4u}, slot + 1u});
        p += 4;
        if (!in_obj && parent.index && (parent.index & (stride - 1)) == 0)
          array_samples[parent.tape_slot].push_back(slot);
        ++parent.index;
        after_value = true;
      } else {
        const auto off = static_cast<std::size_t>(p - begin);
        return fail((c == 't' || c == 'f' || c == 'n')
                        ? ErrorCode::invalid_token
                        : ErrorCode::unexpected_token,
                    off, "expected JSON value");
      }
    }
  }

  template <bool AllowDuplicateKeys = false, class R>
  auto read(R& reader, typename R::state_type& state, std::size_t max_depth)
      -> bool {
    const auto input_size = reader.input(state).size();
    if (input_size > dom_max_input_size) {
      ::hosq::detail::report_reader_error(
          reader, state,
          {ErrorCode::out_of_range, 0, "JSON DOM document exceeds 2 GiB"});
      return false;
    }
    if (input.size() >= 64) {
      tape.reserve(input.size() / 12 + 16);
    }
    if constexpr (FastDomReaderState<typename R::state_type>) {
      if (::hosq::detail::reader_error(reader, state)) return false;
      return read_fast<AllowDuplicateKeys>(reader, state, max_depth);
    }
    std::vector<std::uint32_t> open;
    open.reserve(16);
    return visit_validated_value<AllowDuplicateKeys>(
        reader, state,
        [&](auto parents, ValueRange range) {
          // The validator reports completed values in postorder. Reserve each
          // ancestor at its first descendant and patch its link at its close.
          while (open.size() < parents.size()) {
            open.push_back(static_cast<std::uint32_t>(tape.size()));
            tape.emplace_back();
          }
          CompactRange source{static_cast<std::uint32_t>(range.offset),
                              static_cast<std::uint32_t>(range.length)};
          std::uint32_t slot;
          if (open.size() == parents.size()) {
            slot = static_cast<std::uint32_t>(tape.size());
            tape.push_back({source, slot + 1});
          } else {
            slot = open.back();
            open.pop_back();
            tape[slot] = {source, static_cast<std::uint32_t>(tape.size())};
          }
          if (parents.empty()) {
            root.range = source;
          } else {
            const auto& parent = parents.back();
            if (parent.begin.type == TokenType::ArrayBegin && parent.index &&
                parent.index % stride == 0)
              array_samples[open.back()].push_back(slot);
          }
        },
        max_depth);
  }
};

template <bool Indexed>
using DomStorage = std::conditional_t<Indexed, IndexedDomData, DeferredDomData>;

// RFC 6901 string form, not a URI fragment. Values are selected by decoded
// object names and canonical zero-based array indices; no Unicode normalization.
inline auto valid_dom_pointer(std::string_view pointer) -> bool {
  if (pointer.empty()) return true;
  if (pointer.front() != '/' ||
      ::hosq::detail::invalid_utf8_offset(pointer) != pointer.size())
    return false;
  for (auto pos = pointer.find('~'); pos != pointer.npos;
       pos = pointer.find('~', pos + 2)) {
    if (pos + 1 == pointer.size() ||
        (pointer[pos + 1] != '0' && pointer[pos + 1] != '1'))
      return false;
  }
  return true;
}

// Consume one component of a validated pointer. Plain names borrow the
// pointer; only escaped components need scratch storage.
inline auto take_dom_pointer_token(std::string_view& pointer,
                                   std::string& scratch) -> std::string_view {
  pointer.remove_prefix(1);
  const auto token = pointer.substr(0, pointer.find('/'));
  pointer.remove_prefix(token.size());
  if (token.find('~') == token.npos) return token;
  scratch.clear();
  for (std::size_t i = 0; i < token.size(); ++i) {
    if (token[i] == '~')
      scratch += token[++i] == '0' ? '~' : '/';
    else
      scratch += token[i];
  }
  return scratch;
}

inline auto dom_array_index(std::string_view part, std::size_t& index) -> bool {
  if (part.empty() || (part.size() > 1 && part.front() == '0')) return false;
  const auto parsed =
      std::from_chars(part.data(), part.data() + part.size(), index);
  return parsed.ec == std::errc{} && parsed.ptr == part.data() + part.size();
}

inline auto indexed_dom_lookup(const IndexedDomData& data,
                               std::string_view pointer, SourceRange& range)
    -> bool {
  auto* node = &data.root;
  std::string scratch;
  while (!pointer.empty()) {
    const auto part = take_dom_pointer_token(pointer, scratch);
    if (!node->count) return false;
    if (data.input[node->range.offset] == '[') {
      std::size_t index;
      if (!dom_array_index(part, index) || index >= node->count) return false;
      node = &data.elements[node->first + index];
    } else {
      auto first = data.members.begin() + node->first;
      auto last = first + node->count;
      if (node->count <= dom_linear_limit) {
        auto it = std::find_if(first, last, [&](const auto& entry) {
          return data.member_name(entry) == part;
        });
        if (it == last) return false;
        node = &it->node;
        continue;
      }
      auto it =
          std::lower_bound(first, last, part, [&](const auto& entry, auto name) {
            return data.member_name(entry) < name;
          });
      if (it == last || data.member_name(*it) != part) return false;
      node = &it->node;
    }
  }
  range = {node->range.offset, node->range.length};
  return true;
}

template <class R>
auto resolve_dom_scalar(R& reader, typename R::state_type& state) -> void {
  DecodeContext<void, R> ctx{reader, state};
  if constexpr (requires { ext::ScanScalar<R>::resolved(ctx); })
    (void)ext::ScanScalar<R>::resolved(ctx);
  else
    (void)ext::ScanScalar<R>{}(ctx);
}

inline auto tape_dom_lookup(const DeferredDomData& data,
                            std::string_view pointer, SourceRange& range)
    -> bool {
  std::size_t node = 0;
  std::string scratch;
  std::string decoded;
  while (!pointer.empty()) {
    const auto part = take_dom_pointer_token(pointer, scratch);
    const auto& parent = data.tape[node];
    auto child = node + 1;
    if (child == parent.next) return false;
    if (data.input[parent.range.offset] == '[') {
      std::size_t index;
      if (!dom_array_index(part, index)) return false;
      if (index >= DeferredDomData::stride) {
        const auto it = data.array_samples.find(node);
        const auto block = index / DeferredDomData::stride;
        if (it == data.array_samples.end() || block > it->second.size())
          return false;
        child = it->second[block - 1];
        index %= DeferredDomData::stride;
      }
      while (index && child < parent.next) {
        child = data.tape[child].next;
        --index;
      }
    } else {
      // Between siblings the validated source contains only punctuation,
      // whitespace and the key. Values are skipped by their tape links.
      const char* first = data.input.data() + parent.range.offset + 1;
      while (child < parent.next) {
        const auto& entry = data.tape[child];
        const char* last = data.input.data() + entry.range.offset;
        while (first < last && *first != '"') ++first;
        while (first < last && last[-1] != '"') --last;
        if (last - first < 2) return false;
        auto name = std::string_view(first + 1, last - first - 2);
        if (name.find('\\') != name.npos) {
          if (!string_codec::unescape_json_string(name, decoded)) return false;
          name = decoded;
        }
        if (name == part) break;
        first = data.input.data() + entry.range.offset + entry.range.length;
        child = entry.next;
      }
    }
    if (child == parent.next) return false;
    node = child;
  }
  range = {data.tape[node].range.offset, data.tape[node].range.length};
  return true;
}

struct DomAccess {
  template <bool Indexed, std::size_t MaxDepth, ReaderConcept R>
  static auto capture(R& reader, typename R::state_type& state)
      -> BasicDom<Indexed, MaxDepth>;
};
}  // namespace detail

/// An untyped selection. It retains the owned source across DOM destruction or
/// reassignment. Borrowed pipeline results require a DOM/selection owner to
/// live.
template <std::size_t MaxDepth = 128>
class DomSelection {
 public:
  [[nodiscard]] auto exists() const noexcept -> bool {
    return data_ && error_.is_ok();
  }

  [[nodiscard]] auto source() const noexcept -> std::string_view {
    if (!exists()) return {};
    return std::string_view(data_->input).substr(range_.offset, range_.length);
  }

  /// Apply the supplied Elem/schema's decoder pipeline. Lookup performs no
  /// conversion or unescaping of the selected value. Diagnostics refer to the
  /// owned DOM.
  template <class T>
    requires ::hosq::detail::RequiredDecoderAcceptableT<T>
  [[nodiscard]] auto decode_into(T& output, DecodeOptions options = {}) const
      -> Error {
    if (!exists()) return error_;
    auto error = decode_document_into<FastReader<MaxDepth>>(
        output, source(), {.error_path = false});
    if (error) {
      error.offset += range_.offset;
      if (options.error_path)
        error.path = ::hosq::detail::locate_error_path<FastReader<MaxDepth>>(
            data_->input, error.offset);
    }
    return error;
  }

 private:
  template <bool, std::size_t>
  friend class BasicDom;
  DomSelection(std::shared_ptr<const detail::DomData> data,
               detail::SourceRange range, Error error)
      : data_(std::move(data)), range_(range), error_(std::move(error)) {}

  std::shared_ptr<const detail::DomData> data_;
  detail::SourceRange range_{};
  Error error_;
};

/// Owned, validated arbitrary JSON. Indexed stores direct children and source
/// ranges. Deferred stores a preorder tape and decodes object names on lookup.
/// Copies share immutable ownership.
template <bool Indexed, std::size_t MaxDepth = 128>
class BasicDom {
 public:
  BasicDom() = default;

  /// Validate one whole document before publishing its owned source/index.
  /// An unsuccessful assignment leaves this DOM unchanged.
  [[nodiscard]] auto assign(std::string_view input, DomOptions options = {})
      -> Error {
    // Copy first: input may be a selection borrowed from this DOM itself.
    auto owned = std::make_shared<detail::DomStorage<Indexed>>();
    owned->input.assign(input);
    return assign_owned(std::move(owned), options);
  }

  /// Move-assign an owned JSON string without copying the source buffer.
  template <std::same_as<std::string> S>
  [[nodiscard]] auto assign(S&& input, DomOptions options = {}) -> Error {
    auto owned = std::make_shared<detail::DomStorage<Indexed>>();
    owned->input = std::move(input);
    return assign_owned(std::move(owned), options);
  }

 private:
  [[nodiscard]] auto assign_owned(
      std::shared_ptr<detail::DomStorage<Indexed>> owned, DomOptions options)
      -> Error {
    FastReader<MaxDepth> reader;
    typename FastReader<MaxDepth>::state_type state;
    reader.reset(state, owned->input);
    auto finish_error = [&] {
      auto error = reader.error(state);
      if (error && options.error_path)
        error.path = ::hosq::detail::locate_error_path<FastReader<MaxDepth>>(
            owned->input, error.offset);
      return error;
    };
    if (!reader.next_token(state)) return finish_error();
    const bool ok = options.allow_duplicate_keys
                        ? owned->template read<true>(reader, state, MaxDepth)
                        : owned->template read<false>(reader, state, MaxDepth);
    if (!ok) return finish_error();
    if (!hosq::next_token<Expect::document_end>(reader, state))
      return finish_error();
    if (reader.current_token(state).type != TokenType::End)
      return {ErrorCode::trailing_data, reader.current_token(state).offset,
              "expected end of DOM document"};
    data_ = std::move(owned);
    return Error::ok();
  }

 public:
  [[nodiscard]] auto source() const noexcept -> std::string_view {
    if (!data_) return {};
    return std::string_view(data_->input)
        .substr(data_->root.range.offset, data_->root.range.length);
  }

  [[nodiscard]] auto operator[](std::string_view pointer) const
      -> DomSelection<MaxDepth> {
    if (!data_)
      return {data_, {}, {ErrorCode::invalid_state, 0, "DOM has no document"}};
    if (pointer.empty())
      return {data_,
              {data_->root.range.offset, data_->root.range.length},
              Error::ok()};
    if (!detail::valid_dom_pointer(pointer))
      return {data_, {}, {ErrorCode::invalid_token, 0, "invalid JSON Pointer"}};
    detail::SourceRange range{};
    bool found = false;
    if constexpr (Indexed) {
      found = detail::indexed_dom_lookup(*data_, pointer, range);
    } else {
      found = detail::tape_dom_lookup(*data_, pointer, range);
    }
    return {data_, range,
            found ? Error::ok()
                  : Error{ErrorCode::missing_required, data_->root.range.offset,
                          "JSON Pointer does not select a value"}};
  }

 private:
  friend struct detail::DomAccess;
  std::shared_ptr<const detail::DomStorage<Indexed>> data_;
};

template <std::size_t MaxDepth = 128>
using GenericDom = BasicDom<true, MaxDepth>;
template <std::size_t MaxDepth = 128>
using DeferredDom = BasicDom<false, MaxDepth>;

namespace detail {
template <bool Indexed, std::size_t MaxDepth, ReaderConcept R>
auto DomAccess::capture(R& reader, typename R::state_type& state)
    -> BasicDom<Indexed, MaxDepth> {
  BasicDom<Indexed, MaxDepth> output;
  if (::hosq::detail::reader_error(reader, state)) return output;
  if constexpr (reader_traits_t<R>::format != Format::json) {
    ::hosq::detail::report_reader_error(
        reader, state,
        {ErrorCode::unsupported_type, reader.current_token(state).offset,
         "JSON DOM capture requires a JSON Reader"});
  } else {
    auto owned = std::make_shared<DomStorage<Indexed>>();
    if (!owned->read(reader, state, MaxDepth)) return output;
    const auto begin = owned->root.range.offset;
    owned->input = reader.input(state).as_string_view().substr(
        begin, owned->root.range.length);
    owned->root.range.offset = 0;
    if constexpr (Indexed) {
      for (auto& node : owned->elements) node.range.offset -= begin;
      for (auto& entry : owned->members) {
        entry.node.range.offset -= begin;
        if (!(entry.name.length & IndexedDomData::escaped_name_bit))
          entry.name.offset -= begin;
      }
    } else {
      for (auto& entry : owned->tape) entry.range.offset -= begin;
    }
    output.data_ = std::move(owned);
  }
  return output;
}

template <bool Indexed, std::size_t MaxDepth>
struct DecodeDom {
  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> BasicDom<Indexed, MaxDepth> {
    return DomAccess::capture<Indexed, MaxDepth>(ctx.reader(),
                                                 ctx.reader_state());
  }
};

struct EncodeDom {
  template <bool Indexed, std::size_t MaxDepth, class Context>
  auto operator()(const BasicDom<Indexed, MaxDepth>& dom, Context& ctx) const
      -> void {
    auto& writer = ctx.writer();
    using W = std::remove_cvref_t<decltype(writer)>;
    if (::hosq::detail::writer_error(writer)) return;
    if constexpr (writer_traits_t<W>::format != Format::json) {
      ::hosq::detail::report_writer_error(
          writer, {ErrorCode::unsupported_type, writer.output().size(),
                   "JSON DOM replay requires a JSON Writer"});
    } else {
      if (dom.source().empty()) {
        ::hosq::detail::report_writer_error(
            writer, {ErrorCode::invalid_state, writer.output().size(),
                     "DOM has no document to encode"});
        return;
      }
      FastReader<MaxDepth> reader;
      typename FastReader<MaxDepth>::state_type state;
      reader.reset(state, dom.source());
      while (reader.next_token(state)) {
        auto token = reader.current_token(state);
        if (token.type == TokenType::End) return;
        if (token.type == TokenType::Scalar) {
          resolve_dom_scalar(reader, state);
          token = reader.current_token(state);
          if (::hosq::detail::reader_error(reader, state)) break;
          const auto bytes = dom.source().substr(token.offset, token.length);
          const auto buffer =
              writer.write({token.length, token.type, token.context});
          if (::hosq::detail::writer_error(writer)) break;
          if (buffer.size() < bytes.size()) {
            ::hosq::detail::report_writer_error(
                writer, {ErrorCode::write_failed, writer.output().size(),
                         "JSON Writer returned a short scalar buffer"});
            break;
          }
          std::copy(bytes.begin(), bytes.end(), buffer.begin());
          if (!writer.commit(bytes.size())) {
            if (::hosq::detail::writer_error(writer).is_ok())
              ::hosq::detail::report_writer_error(
                  writer, {ErrorCode::write_failed, writer.output().size(),
                           "JSON Writer refused scalar commit"});
            break;
          }
        } else {
          (void)writer.write({0, token.type, 0});
          if (::hosq::detail::writer_error(writer)) break;
        }
      }
      if (::hosq::detail::writer_error(writer)) {
        // The failed token belongs to the DOM's validated source. Its input
        // location composes with the path of the enclosing schema.
        if constexpr (requires { writer.append_error_parent(PathSegment{}); }) {
          auto path = ::hosq::detail::locate_error_path<SimpleReader>(
              dom.source(), reader.current_token(state).offset);
          for (auto it = path.rbegin(); it != path.rend(); ++it)
            writer.append_error_parent(std::move(*it));
        }
        return;
      }
      ::hosq::detail::report_writer_error(
          writer, {ErrorCode::invalid_state, writer.output().size(),
                   "validated DOM source could not be replayed"});
    }
  }
};
}  // namespace detail
}  // namespace hosq::json

namespace hosq::decode {
/// Capture the current arbitrary JSON subtree, validating all of its contents.
template <std::size_t MaxDepth = 128>
inline constexpr auto json_dom = step<json::detail::DecodeDom<true, MaxDepth>>;
template <std::size_t MaxDepth = 128>
inline constexpr auto json_deferred =
    step<json::detail::DecodeDom<false, MaxDepth>>;
}  // namespace hosq::decode

namespace hosq::encode {
/// Replay the owned JSON value, preserving scalar lexemes and JSON kinds.
inline constexpr auto json_dom = step<json::detail::EncodeDom>;
}  // namespace hosq::encode
