#pragma once

#include <concepts>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <istream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#include "hosq/detail/document_storage.hh"
#include "hosq/hosq.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

/// Own a prepared input and the last successfully decoded value. Copying a
/// parsed document shares its lifetime. Views alone do not extend it.
template <class T = Dom>
// Assignment by value handles both copy and move.
// NOLINTNEXTLINE(cppcoreguidelines-special-member-functions)
class Document {
 public:
  static constexpr std::size_t padding_bytes = 64;
  Document() = default;
  Document(const Document&) = default;

  Document(Document&& other) noexcept : owner_(std::move(other.owner_)) {
    pending_.swap(other.pending_);
  }

  auto operator=(Document other) noexcept -> Document& {
    owner_.swap(other.owner_);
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

  /// Pending input and a previously published value may coexist.
  [[nodiscard]] auto prepared() const noexcept -> bool;
  [[nodiscard]] explicit operator bool() const noexcept;
  [[nodiscard]] auto share() const noexcept -> std::shared_ptr<const T>;
  [[nodiscard]] auto operator*() const& -> const T&;
  [[nodiscard]] auto operator->() const& -> const T*;
  auto operator*() const&& -> const T& = delete;
  auto operator->() const&& -> const T* = delete;

 private:
  struct State {
    std::string storage;

    struct Empty {};

    [[no_unique_address]] std::conditional_t<std::same_as<T, Dom>, Empty,
                                             detail::DocumentStorage> decoded;
    T value{};

    explicit State(std::string& bytes) : storage(std::exchange(bytes, {})) {}
  };

  std::shared_ptr<const State> owner_;
  std::string pending_;  // Empty means no input, even an empty file has padding.
  auto load(std::istream&, std::size_t) -> std::error_code;
  template <ReaderConcept R, class U>
  friend auto parse(Document<U>&, DecodeOptions) -> Error;
};

/// Consume the prepared input once. A failed parse leaves the last result valid.
template <ReaderConcept R, class T>
[[nodiscard]] auto parse(Document<T>& doc, DecodeOptions options = {}) -> Error;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq {

template <class T>
void Document<T>::assign(std::string_view input) {
  // Reserve before replacing any pending bytes, including room for the suffix.
  pending_.reserve(input.size() > pending_.max_size() - padding_bytes
                       ? std::string::npos
                       : input.size() + padding_bytes);
  pending_.assign(input);
  pending_.append(padding_bytes, '\0');
}

template <class T>
template <class S>
  requires std::same_as<S, std::string>
void Document<T>::assign(S&& input) {
  input.append(padding_bytes, '\0');
  pending_ = std::forward<S>(input);
}

template <class T>
auto Document<T>::read(const std::filesystem::path& path) -> std::error_code {
  pending_.clear();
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
    pending_.clear();
    return std::make_error_code(std::errc::io_error);
  }
  return {};
}

template <class T>
auto Document<T>::read(std::istream& stream) -> std::error_code {
  pending_.clear();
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
auto Document<T>::prepared() const noexcept -> bool {
  return !pending_.empty();
}

template <class T>
Document<T>::operator bool() const noexcept {
  return bool(owner_);
}

template <class T>
auto Document<T>::share() const noexcept -> std::shared_ptr<const T> {
  if (!owner_) return {};
  return {owner_, &owner_->value};
}

template <class T>
auto Document<T>::operator*() const& -> const T& {
  return owner_->value;
}

template <class T>
auto Document<T>::operator->() const& -> const T* {
  return &owner_->value;
}

template <ReaderConcept R, class T>
auto parse(Document<T>& doc, DecodeOptions options) -> Error {
  if (!doc.prepared())
    return {.code = ErrorCode::invalid_state,
            .offset = 0,
            .detail = "no prepared input"};
  auto next = std::make_shared<typename Document<T>::State>(doc.pending_);
  auto& storage = next->storage;
  std::string_view input{storage.data(),
                         storage.size() - Document<T>::padding_bytes};
  auto read = [&]<class Reader>() -> Error {
    if constexpr (std::same_as<T, Dom>)
      return hosq::parse<Reader>(next->value, input, options);
    else {
      next->decoded.bind(input);
      return Decoder<Reader>(next->decoded)
          .decode_document(next->value, input, options);
    }
  };
  using Backend = ext::DecodeDom<R>;
  auto decode = [&]() -> Error {
    if constexpr (requires { typename Backend::DocumentReader; }) {
      if constexpr (std::same_as<T, Dom>) {
        if (Backend::template document<Document<T>::padding_bytes>(
                next->value, std::span<char>(storage)))
          return Error::ok();
        next->value = Dom{};
      }
      return read.template operator()<typename Backend::DocumentReader>();
    } else
      return read.template operator()<R>();
  };
  if (auto error = decode()) return error;
  doc.owner_ = std::move(next);
  return Error::ok();
}

}  // namespace hosq
