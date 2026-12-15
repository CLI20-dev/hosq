#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <istream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#include "hosq/detail/document_storage.hh"
#include "hosq/detail/dom_parse.hh"
#include "hosq/encoder.hh"
#include "hosq/types.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

template <WriterConcept W>
  requires std::constructible_from<W, std::string&>
[[nodiscard]] auto dump(DomView dom, std::string& output) -> Error;

template <WriterConcept W>
  requires std::constructible_from<W, std::string&>
[[nodiscard]] auto dump(const Dom& dom, std::string& output) -> Error;

namespace detail {

inline constexpr std::size_t document_padding = 64;

}  // namespace detail

/// Single owner of a prepared input and its decoded value. Move the document
/// to transfer ownership. References are invalidated by reset or a new parse.
template <class T = Dom>
class Document {
 public:
  static constexpr std::size_t padding_bytes = detail::document_padding;
  Document() = default;
  /// Reserve dynamic DOM nodes, including keys and containers.
  explicit Document(std::size_t initial_nodes)
    requires std::same_as<T, Dom>;
  ~Document() = default;
  Document(const Document&) = delete;
  auto operator=(const Document&) -> Document& = delete;

  Document(Document&& other) noexcept
      : owner_(std::move(other.owner_)),
        source_(std::move(other.source_)),
        borrowed_(std::exchange(other.borrowed_, {})) {
    pending_.swap(other.pending_);
  }

  auto operator=(Document&& other) noexcept -> Document& {
    if (this == &other) return *this;
    owner_ = std::move(other.owner_);
    source_ = std::move(other.source_);
    borrowed_ = std::exchange(other.borrowed_, {});
    pending_.clear();
    pending_.swap(other.pending_);
    return *this;
  }

  /// Read into the final input allocation. I/O failure cancels pending input.
  [[nodiscard]] auto read(const std::filesystem::path& path) -> std::error_code;
  [[nodiscard]] auto read(std::istream& stream) -> std::error_code;
  /// Copy an input, or transfer a string and extend its suffix before parsing.
  void assign(std::string_view input);
  template <class S>
    requires std::same_as<S, std::string>
  void assign(S&& input);

  /// Snapshot a DOM subtree for projection. The source may then be destroyed.
  void assign(DomView source)
    requires(!std::same_as<T, Dom>);
  /// Lend the whole writable buffer. The next padding_bytes after size
  /// are cleared by HOSQ. Insufficient space cancels the pending input.
  void borrow(std::span<char> buffer, std::size_t size) noexcept
    requires std::same_as<T, Dom>;
  /// Discard both pending input and the result. Retain capacity.
  void reset() noexcept;
  [[nodiscard]] explicit operator bool() const noexcept;

  /// Empty until a successful parse, including after reset.
  [[nodiscard]] auto view() const& noexcept -> DomView
    requires std::same_as<T, Dom>;
  [[nodiscard]] auto view() const&& -> DomView
    requires std::same_as<T, Dom>
  = delete;

  [[nodiscard]] auto operator*() & -> T& {
    if (!owner_ || !owner_->value) std::terminate();
    return *owner_->value;
  }

  [[nodiscard]] auto operator->() & -> T* { return std::addressof(**this); }

  [[nodiscard]] auto operator*() const& -> const T&;
  [[nodiscard]] auto operator->() const& -> const T*;
  auto operator*() const&& -> const T& = delete;
  auto operator->() const&& -> const T* = delete;

 private:
  /// Pending input and a previously published value may coexist.
  [[nodiscard]] auto prepared() const noexcept -> bool;

  struct State {
    std::string storage;
    std::uint16_t staged{};
    bool small{};

    struct Empty {
      Empty() = default;

      explicit Empty(std::span<std::byte>) {}
    };

    State() = default;

    explicit State(std::span<std::byte> buffer) : decoded(buffer) {}

    [[no_unique_address]] std::conditional_t<std::same_as<T, Dom>, Empty,
                                             detail::DocumentStorage> decoded;
    std::unique_ptr<Dom> source;
    std::optional<T> value;
  };

  // Keep the owned bytes alive through destruction of the decoded value.
  // Large inputs and moved strings still use their own allocation.
  static constexpr std::size_t small_limit = 256;

  struct Buffer {
    std::array<char, small_limit + padding_bytes> bytes;

    // A small typed document can also hold its first few array elements.
    // Keep this separate from the readable input padding.
    struct EmptyBuffer {
      explicit operator std::span<std::byte>() noexcept { return {}; }
    };

    [[no_unique_address]] std::conditional_t<std::same_as<T, Dom>, EmptyBuffer,
                                             std::array<std::byte, 64>> scratch;
  };

  struct SmallState : Buffer, State {
    SmallState() : State(std::span<std::byte>(this->scratch)) {
      this->small = true;
    }
  };

  struct Release {
    void operator()(State* state) const noexcept {
      if (state->small)
        std::default_delete<SmallState>{}(static_cast<SmallState*>(state));
      else
        std::default_delete<State>{}(state);
    }
  };

  // DomView points into the Dom itself. Keep that address stable on move.
  std::unique_ptr<State, Release> owner_;
  std::unique_ptr<Dom> source_;

  std::optional<std::span<char>> borrowed_;
  void cancel() noexcept;
  void discard() noexcept;
  std::string pending_;  // Empty means no input, even an empty file has padding.
  auto load(std::istream&, std::size_t) -> std::error_code;
  template <ReaderConcept R, class U>
  friend auto parse(Document<U>&, DecodeOptions) -> Error;
};

/// Fixed node storage. Only borrow() leaves input ownership with the caller.
template <std::size_t N>
class Document<StaticDom<N>> {
 public:
  // User-provided so Document{} does not zero all N unused node slots.
  // NOLINTNEXTLINE(modernize-use-equals-default)
  Document() noexcept {}

  ~Document() = default;

  Document(const Document&) = delete;
  auto operator=(const Document&) -> Document& = delete;
  Document(Document&&) = delete;
  auto operator=(Document&&) -> Document& = delete;

  void assign(std::string_view input) { stage(std::string(input)); }

  template <class S>
    requires std::same_as<S, std::string>
  void assign(S&& input) {
    stage(std::forward<S>(input));
  }

  static constexpr std::size_t padding_bytes = detail::document_padding;
  void borrow(std::span<char> buffer, std::size_t size) noexcept;

  void reset() noexcept {
    value_.reset();
    pending_.reset();
    storage_.reset();
    data_ = nullptr;
    size_ = 0;
    ready_ = false;
  }

  [[nodiscard]] explicit operator bool() const noexcept {
    return !value_.empty();
  }

  [[nodiscard]] auto view() const& noexcept -> DomView { return value_.view(); }

  [[nodiscard]] auto view() const&& -> DomView = delete;

  [[nodiscard]] auto operator*() const& noexcept -> const StaticDom<N>& {
    return value_;
  }

  [[nodiscard]] auto operator->() const& noexcept -> const StaticDom<N>* {
    return &value_;
  }

  auto operator*() const&& -> const StaticDom<N>& = delete;
  auto operator->() const&& -> const StaticDom<N>* = delete;

 private:
  [[nodiscard]] auto prepared() const noexcept -> bool { return ready_; }

  void stage(std::string&& input) noexcept {
    pending_.emplace(std::move(input));
    data_ = nullptr;
    size_ = 0;
    ready_ = true;
  }

  // Preparing the next input must leave views of the current tree valid.
  std::optional<std::string> storage_;
  std::optional<std::string> pending_;
  StaticDom<N> value_;
  char* data_{};
  std::size_t size_{};
  bool ready_{};
  template <ReaderConcept R, class U>
  friend auto parse(Document<U>&, DecodeOptions) -> Error;
};

/// Serialize the current result without consuming pending input.
template <WriterConcept W, class T>
  requires std::constructible_from<W, std::string&> &&
           (detail::DecoderAcceptableT<T> ||
            requires(const Document<T>& d) { d.view(); })
[[nodiscard]] auto dump(const Document<T>& doc, std::string& output) -> Error;

/// Consume one prepared input. On failure the destination is empty.
template <ReaderConcept R, class T>
[[nodiscard]] auto parse(Document<T>& doc, DecodeOptions options = {}) -> Error;

/// Infer the schema for a reader such as cli::Reader.
template <template <class...> class R, class T>
  requires ReaderConcept<R<T>>
[[nodiscard]] auto parse(Document<T>& doc, DecodeOptions options = {}) -> Error;

// Readers with an optional static configuration after the schema.
template <template <class, auto...> class R, class T>
  requires ReaderConcept<R<T>> && requires { typename R<T, R<T>::options>; }
[[nodiscard]] auto parse(Document<T>& doc, DecodeOptions options = {}) -> Error;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq {

template <WriterConcept W>
  requires std::constructible_from<W, std::string&>
auto dump(DomView dom, std::string& output) -> Error {
  W writer(output);
  if (!detail::encode_dom_value(dom, writer)) return detail::dump_error(writer);
  (void)writer.write(WriteRequest{
      .length = 0,
      .type = TokenType::End,
      .context = 0,
  });
  return writer.error();
}

template <WriterConcept W>
  requires std::constructible_from<W, std::string&>
auto dump(const Dom& dom, std::string& output) -> Error {
  return dump<W>(dom.view(), output);
}

template <WriterConcept W, class T>
  requires std::constructible_from<W, std::string&> &&
           (detail::DecoderAcceptableT<T> ||
            requires(const Document<T>& d) { d.view(); })
auto dump(const Document<T>& doc, std::string& output) -> Error {
  if (!doc)
    return {.code = ErrorCode::invalid_state,
            .offset = 0,
            .detail = "document has no parsed value"};
  if constexpr (requires { doc.view(); })
    return dump<W>(doc.view(), output);
  else
    return dump<W>(*doc, output);
}

template <class T>
Document<T>::Document(std::size_t initial_nodes)
  requires std::same_as<T, Dom>
{
  if (initial_nodes) {
    owner_.reset(std::make_unique<State>().release());
    owner_->value.emplace(initial_nodes);
  }
}

template <class T>
auto Document<T>::view() const& noexcept -> DomView
  requires std::same_as<T, Dom>
{
  return owner_ && owner_->value ? owner_->value->view() : DomView{};
}

template <class T>
void Document<T>::assign(std::string_view input) {
  source_.reset();
  borrowed_.reset();
  // Staging must never overwrite an input still referenced by a live view.
  if (input.size() <= small_limit && pending_.empty() &&
      (!owner_ || (owner_->small && !*this))) {
    if (!owner_) owner_.reset(std::make_unique<SmallState>().release());
    auto* bytes = static_cast<SmallState&>(*owner_).bytes.data();
    if (!input.empty()) std::memmove(bytes, input.data(), input.size());
    std::memset(bytes + input.size(), 0, padding_bytes);
    owner_->staged = static_cast<std::uint16_t>(input.size() + padding_bytes);
    return;
  }
  // Reserve before replacing any pending bytes, including room for the suffix.
  pending_.reserve(input.size() > pending_.max_size() - padding_bytes
                       ? std::string::npos
                       : input.size() + padding_bytes);
  pending_.assign(input);
  pending_.append(padding_bytes, '\0');
  if (owner_) owner_->staged = 0;
}

template <class T>
template <class S>
  requires std::same_as<S, std::string>
void Document<T>::assign(S&& input) {
  source_.reset();
  borrowed_.reset();
  input.append(padding_bytes, '\0');
  pending_ = std::forward<S>(input);
  if (owner_) owner_->staged = 0;
}

template <class T>
auto Document<T>::read(const std::filesystem::path& path) -> std::error_code {
  cancel();
  std::error_code ec;
  const auto bytes = std::filesystem::file_size(path, ec);
  if (ec) return ec;
  if (bytes > std::string{}.max_size() - padding_bytes)
    return std::make_error_code(std::errc::file_too_large);
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return std::make_error_code(std::errc::io_error);
  if (auto error = load(stream, static_cast<std::size_t>(bytes))) return error;
  if (!stream.eof() &&
      (stream.peek() != std::char_traits<char>::eof() || stream.bad())) {
    cancel();
    return std::make_error_code(std::errc::io_error);
  }
  return {};
}

template <class T>
auto Document<T>::read(std::istream& stream) -> std::error_code {
  cancel();
  return load(stream, 0);
}

template <class T>
auto Document<T>::load(std::istream& stream, std::size_t hint)
    -> std::error_code {
  std::string bytes;
  bytes.swap(pending_);
  constexpr std::size_t chunk = 65536;
  std::size_t n = 0;
  bool failed = false;
  for (;;) {
    if (!stream) return std::make_error_code(std::errc::io_error);
    const auto request = hint ? hint : chunk;
    if (request > bytes.max_size() - padding_bytes - n ||
        !std::in_range<std::streamsize>(request))
      return std::make_error_code(std::errc::file_too_large);
    const auto size = n + request + padding_bytes;
    auto fill = [&](char* p, std::size_t) noexcept -> std::size_t {
#if defined(__cpp_exceptions)
      try {
#endif
        stream.read(p + n, static_cast<std::streamsize>(request));
#if defined(__cpp_exceptions)
      } catch (...) {
        if (!stream.eof() || stream.bad()) {
          failed = true;
          return 0;
        }
      }
#endif
      n += static_cast<std::size_t>(stream.gcount());
      return n;
    };
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    bytes.resize_and_overwrite(size, fill);
#else
    bytes.resize(size);
    bytes.resize(fill(bytes.data(), size));
#endif
    if (failed || stream.bad() || (!stream.eof() && stream.fail()))
      return std::make_error_code(std::errc::io_error);
    if (stream.eof()) {
      // A successful read to EOF must not look like an I/O failure.
      if (hint && n < hint) return std::make_error_code(std::errc::io_error);
      if (!(stream.exceptions() & std::ios::eofbit))
        stream.clear(std::ios::eofbit);
      break;
    }
    // A regular file has a known extent. For a stream, keep reading
    // until a short read, including when a chunk ends exactly at EOF.
    if (hint) break;
  }
  assign(std::move(bytes));
  return {};
}

template <class T>
void Document<T>::cancel() noexcept {
  if (owner_) owner_->staged = 0;
  pending_.clear();
  source_.reset();
  borrowed_.reset();
}

template <class T>
void Document<T>::assign(DomView source)
  requires(!std::same_as<T, Dom>)
{
  cancel();
  if (!source.empty()) source_ = std::make_unique<Dom>(source);
}

namespace detail {

inline auto prepare_loan(std::span<char> buffer, std::size_t size) noexcept
    -> std::span<char> {
  constexpr auto padding = Document<>::padding_bytes;
  if (size > buffer.size() || buffer.size() - size < padding) return {};
  std::memset(buffer.data() + size, 0, padding);
  return buffer.first(size + padding);
}

}  // namespace detail

template <class T>
void Document<T>::borrow(std::span<char> buffer, std::size_t size) noexcept
  requires std::same_as<T, Dom>
{
  cancel();
  auto loan = detail::prepare_loan(buffer, size);
  if (!loan.empty()) borrowed_ = loan;
}

template <std::size_t N>
void Document<StaticDom<N>>::borrow(std::span<char> buffer,
                                    std::size_t size) noexcept {
  pending_.reset();
  auto loan = detail::prepare_loan(buffer, size);
  ready_ = !loan.empty();
  data_ = loan.data();
  size_ = ready_ ? size : 0;
}

template <class T>
void Document<T>::discard() noexcept {
  if (!owner_) return;

  if constexpr (std::same_as<T, Dom>) {
    if (owner_->value) owner_->value->reset();
  } else {
    owner_->value.reset();
    owner_->decoded.reset();
    owner_->source.reset();
  }
  owner_->storage.clear();
}

template <class T>
void Document<T>::reset() noexcept {
  cancel();
  discard();
  if (owner_ && pending_.capacity() < owner_->storage.capacity())
    pending_.swap(owner_->storage);
}

template <class T>
auto Document<T>::prepared() const noexcept -> bool {
  return (owner_ && owner_->staged) || !pending_.empty() ||
         borrowed_.has_value() || source_ != nullptr;
}

template <class T>
Document<T>::operator bool() const noexcept {
  if (!owner_ || !owner_->value) return false;
  if constexpr (std::same_as<T, Dom>) return !owner_->value->empty();
  return true;
}

template <class T>
auto Document<T>::operator*() const& -> const T& {
  if (!owner_ || !owner_->value) std::terminate();
  return *owner_->value;
}

template <class T>
auto Document<T>::operator->() const& -> const T* {
  return std::addressof(**this);
}

template <ReaderConcept R, class T>
auto parse(Document<T>& doc, DecodeOptions options) -> Error {
  if (!doc.prepared()) {
    doc.reset();
    return {.code = ErrorCode::invalid_state,
            .offset = 0,
            .detail = "no prepared input"};
  }
  if constexpr (requires { doc.value_; }) {
    doc.ready_ = false;
    if (doc.storage_) doc.value_.reset();
    doc.storage_ = std::exchange(doc.pending_, std::nullopt);
    if (doc.storage_)
      return detail::parse_value<R>(doc.value_, doc.storage_->data(),
                                    doc.storage_->size());
    return detail::parse_value<R, true>(doc.value_,
                                        std::exchange(doc.data_, nullptr),
                                        std::exchange(doc.size_, 0));
  } else {
    doc.discard();
    if (!doc.owner_)
      doc.owner_.reset(
          std::make_unique<typename Document<T>::State>().release());
    auto& next = *doc.owner_;
    if (!next.value) next.value.emplace();
    auto& value = *next.value;
    using Backend = ext::DecodeDom<R>;
    auto decode = [&]() -> Error {
      if constexpr (std::same_as<R, DomReader>) {
        if constexpr (!std::same_as<T, Dom>)
          if (doc.source_) {
            next.source = std::move(doc.source_);
            auto view = next.source->view();
            next.decoded.bind(detail::DomInternalAccess::arena(view));
            return detail::Decoder<R>(next.decoded)
                .decode_document(value, view, options);
          }
        return {.code = ErrorCode::invalid_state,
                .offset = 0,
                .detail = "expected a DOM input"};
      } else {
        std::span<char> storage;
        if (doc.borrowed_) {
          if constexpr (std::same_as<T, Dom> &&
                        requires { typename Backend::DocumentReader; }) {
            storage = *doc.borrowed_;
            doc.borrowed_.reset();
          } else
            return {.code = ErrorCode::invalid_state,
                    .offset = 0,
                    .detail = "reader does not support borrowed DOM input"};
        } else if (!next.staged && doc.pending_.empty())
          return {.code = ErrorCode::invalid_state,
                  .offset = 0,
                  .detail = "expected byte input"};
        else if (next.staged) {
          storage = {
              static_cast<typename Document<T>::SmallState&>(next).bytes.data(),
              static_cast<std::size_t>(std::exchange(next.staged, 0))};
        } else {
          next.storage.swap(doc.pending_);
          storage = next.storage;
        }
        std::string_view input{storage.data(),
                               storage.size() - Document<T>::padding_bytes};
        auto read = [&]<class Reader>() -> Error {
          if constexpr (std::same_as<T, Dom>) {
            if constexpr (requires { typename Backend::DocumentReader; })
              return detail::parse_value<Reader>(value, input, options);
            else {
              detail::DocumentStorage workspace{value,
                                                {storage.data(), input.size()}};
              types::Dom root;
              auto result = detail::Decoder<Reader>(workspace).decode_document(
                  root, input, options);
              if (!result) value = std::move(root.value());
              return result;
            }
          } else {
            next.decoded.bind(input);
            return detail::Decoder<Reader>(next.decoded)
                .decode_document(value, input, options);
          }
        };
        if constexpr (requires { typename Backend::DocumentReader; }) {
          if constexpr (std::same_as<T, Dom>) {
            if (Backend::template document<Document<T>::padding_bytes>(
                    value, std::span<char>(storage)))
              return Error::ok();
            value.reset();
          }
          return read.template operator()<typename Backend::DocumentReader>();
        } else
          return read.template operator()<R>();
      }
    };
    auto error = decode();
    if (error) doc.reset();
    return error;
  }
}

template <template <class...> class R, class T>
  requires ReaderConcept<R<T>>
auto parse(Document<T>& doc, DecodeOptions options) -> Error {
  return parse<R<T>>(doc, options);
}

template <template <class, auto...> class R, class T>
  requires ReaderConcept<R<T>> && requires { typename R<T, R<T>::options>; }
auto parse(Document<T>& doc, DecodeOptions options) -> Error {
  return parse<R<T>>(doc, options);
}

}  // namespace hosq
