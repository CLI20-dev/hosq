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

namespace detail {
struct SourceRange {
  std::size_t offset;
  std::size_t length;
};

struct DomNode {
  SourceRange range{};
  std::size_t first = 0;
  std::size_t count = 0;
};

struct DomMember {
  DomNode node;
  SourceRange name;
};

inline constexpr std::size_t dom_linear_limit = 8;

struct DomData {
  std::string input;
  DomNode root{};
};

struct IndexedDomData : DomData {
  std::vector<DomNode> elements;
  std::vector<DomMember> members;
  std::string names;

  auto member_name(const DomMember& member) const -> std::string_view {
    return std::string_view(names).substr(member.name.offset,
                                          member.name.length);
  }

  template <class R>
  auto read(R& reader, typename R::state_type& state, std::size_t max_depth)
      -> bool {
    // Each completed container publishes one contiguous span of children.
    // Siblings at the same depth reuse their staging vector.
    std::vector<std::vector<DomMember>> pending;
    return visit_validated_value(
        reader, state,
        [&](auto parents, ValueRange range) {
          DomNode node{{range.offset, range.length}};
          const auto depth = parents.size();
          if (depth < pending.size() && !pending[depth].empty()) {
            auto& group = pending[depth];
            node.count = group.size();
            if (range.type == TokenType::ArrayBegin) {
              node.first = elements.size();
              for (const auto& entry : group) elements.push_back(entry.node);
            } else {
              if (group.size() > dom_linear_limit)
                std::sort(group.begin(), group.end(),
                          [&](const auto& a, const auto& b) {
                            return member_name(a) < member_name(b);
                          });
              node.first = members.size();
              for (const auto& member : group) members.push_back(member);
            }
            group.clear();
          }
          if (depth) {
            if (depth > pending.size()) pending.resize(depth);
            const auto name = parents.back().name;
            pending[depth - 1].push_back({node, {names.size(), name.size()}});
            names.append(name);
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
  SourceRange range;
  std::size_t next;
};

struct DeferredDomData : DomData {
  static constexpr std::size_t stride = 32;
  std::vector<TapeEntry> tape;
  std::unordered_map<std::size_t, std::vector<std::size_t>> array_samples;

  template <class R>
  auto read(R& reader, typename R::state_type& state, std::size_t max_depth)
      -> bool {
    std::vector<std::size_t> open;
    return visit_validated_value(
        reader, state,
        [&](auto parents, ValueRange range) {
          // The validator reports completed values in postorder. Reserve each
          // ancestor at its first descendant and patch its link at its close.
          while (open.size() < parents.size()) {
            open.push_back(tape.size());
            tape.emplace_back();
          }
          SourceRange source{range.offset, range.length};
          std::size_t slot;
          if (open.size() == parents.size()) {
            slot = tape.size();
            tape.push_back({source, slot + 1});
          } else {
            slot = open.back();
            open.pop_back();
            tape[slot] = {source, tape.size()};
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
  range = node->range;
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
  range = data.tape[node].range;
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
  [[nodiscard]] auto assign(std::string_view input, DecodeOptions options = {})
      -> Error {
    // Copy first: input may be a selection borrowed from this DOM itself.
    auto owned = std::make_shared<detail::DomStorage<Indexed>>();
    owned->input.assign(input);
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
    if (!owned->read(reader, state, MaxDepth)) return finish_error();
    if (!hosq::next_token<Expect::document_end>(reader, state))
      return finish_error();
    if (reader.current_token(state).type != TokenType::End)
      return {ErrorCode::trailing_data, reader.current_token(state).offset,
              "expected end of DOM document"};
    data_ = std::move(owned);
    return Error::ok();
  }

  [[nodiscard]] auto source() const noexcept -> std::string_view {
    if (!data_) return {};
    return std::string_view(data_->input)
        .substr(data_->root.range.offset, data_->root.range.length);
  }

  [[nodiscard]] auto operator[](std::string_view pointer) const
      -> DomSelection<MaxDepth> {
    if (!data_)
      return {data_, {}, {ErrorCode::invalid_state, 0, "DOM has no document"}};
    if (pointer.empty()) return {data_, data_->root.range, Error::ok()};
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
      for (auto& entry : owned->members) entry.node.range.offset -= begin;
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
          if (::hosq::detail::writer_error(writer)) return;
          if (buffer.size() < bytes.size()) {
            ::hosq::detail::report_writer_error(
                writer, {ErrorCode::write_failed, writer.output().size(),
                         "JSON Writer returned a short scalar buffer"});
            return;
          }
          std::copy(bytes.begin(), bytes.end(), buffer.begin());
          if (!writer.commit(bytes.size())) {
            if (::hosq::detail::writer_error(writer).is_ok())
              ::hosq::detail::report_writer_error(
                  writer, {ErrorCode::write_failed, writer.output().size(),
                           "JSON Writer refused scalar commit"});
            return;
          }
        } else {
          (void)writer.write({0, token.type, 0});
          if (::hosq::detail::writer_error(writer)) return;
        }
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
