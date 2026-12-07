#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

#include "hosq/reader_base.hh"
#include "hosq/writer_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

namespace detail {

struct WriteFlag {
  std::uint64_t* word{};
  std::uint64_t mask{};

  [[nodiscard]] auto test() const noexcept -> bool;

  auto set() const noexcept -> void;
};

template <ReaderConcept R>
struct DecodeContextBase {
  using reader_state_type = typename R::state_type;
  using reader_type = R;

 protected:
  explicit DecodeContextBase(R& reader, reader_state_type& state) noexcept;

  [[nodiscard]]
  auto reader() noexcept -> R&;

  [[nodiscard]]
  auto reader() const noexcept -> const R&;

  [[nodiscard]]
  auto reader_state() noexcept -> reader_state_type&;

  [[nodiscard]]
  auto reader_state() const noexcept -> const reader_state_type&;

  [[nodiscard]]
  auto input() const noexcept -> BytesView;

 private:
  std::reference_wrapper<R> reader_;
  std::reference_wrapper<reader_state_type> reader_state_;
};

}  // namespace detail

enum class TryPhase {
  normal,
  first,
};

template <class T, class R, TryPhase Phase = TryPhase::normal>
struct DecodeContext {
  static_assert(ReaderConcept<R>,
                "DecodeContext reader type must satisfy ReaderConcept");
};

template <class T, ReaderConcept R, TryPhase Phase>
struct DecodeContext<T, R, Phase> : private detail::DecodeContextBase<R> {
  template <class, class, TryPhase>
  friend struct DecodeContext;

  using base_type = detail::DecodeContextBase<R>;
  using reader_type = typename base_type::reader_type;
  using reader_state_type = typename base_type::reader_state_type;

  static constexpr auto scan_phase = Phase;

  using base_type::input;
  using base_type::reader;
  using base_type::reader_state;

  explicit DecodeContext(T& value, R& reader, reader_state_type& state,
                         detail::WriteFlag flag = {}) noexcept;

  template <TryPhase OtherPhase>
    requires(Phase == OtherPhase)
  explicit DecodeContext(T& value,
                         DecodeContext<void, R, OtherPhase>& other) noexcept;

  template <TryPhase OtherPhase>
    requires(Phase == TryPhase::normal && OtherPhase == TryPhase::first)
  explicit(false) DecodeContext(DecodeContext<T, R, OtherPhase>& other) noexcept;

  [[nodiscard]]
  auto value() noexcept -> T&;

  [[nodiscard]]
  auto value() const noexcept -> T&;

  auto write_flag() const noexcept -> detail::WriteFlag;

 private:
  std::reference_wrapper<T> elem_;
  mutable detail::WriteFlag flag_;
};

template <ReaderConcept R, TryPhase Phase>
struct DecodeContext<void, R, Phase> : private detail::DecodeContextBase<R> {
  template <class, class, TryPhase>
  friend struct DecodeContext;

  using base_type = detail::DecodeContextBase<R>;
  using reader_type = typename base_type::reader_type;
  using reader_state_type = typename base_type::reader_state_type;

  static constexpr auto scan_phase = Phase;

  using base_type::input;
  using base_type::reader;
  using base_type::reader_state;

  explicit DecodeContext(R& reader, reader_state_type& state) noexcept;

  template <class T, TryPhase OtherPhase>
    requires(!std::same_as<T, void> &&
             (Phase == TryPhase::normal || OtherPhase == TryPhase::first))
  explicit(false) DecodeContext(DecodeContext<T, R, OtherPhase>& other) noexcept;

  template <TryPhase OtherPhase>
    requires(Phase == TryPhase::normal && OtherPhase == TryPhase::first)
  explicit(false)
      DecodeContext(DecodeContext<void, R, OtherPhase>& other) noexcept;
};

namespace detail {

template <WriterConcept W>
struct EncodeContextBase {
 protected:
  explicit EncodeContextBase(W& writer) noexcept;

 public:
  [[nodiscard]]
  auto writer() noexcept -> W&;

  [[nodiscard]]
  auto writer() const noexcept -> W&;

 protected:
  std::reference_wrapper<W> writer_;  // NOLINT
};

}  // namespace detail

template <class T, class W>
struct EncodeContext {
  static_assert(WriterConcept<W>,
                "EncodeContext writer type must satisfy WriterConcept");
};

template <class T, WriterConcept W>
struct EncodeContext<T, W> : private detail::EncodeContextBase<W> {
  template <class, class>
  friend struct EncodeContext;
  using base_type = detail::EncodeContextBase<W>;

  explicit EncodeContext(T& value, W& writer) noexcept;

  using base_type::writer;

  [[nodiscard]]
  auto arg() noexcept -> T&;

  [[nodiscard]]
  auto arg() const noexcept -> T&;

 private:
  std::reference_wrapper<T> arg_;  // NOLINT
};

template <WriterConcept W>
struct EncodeContext<void, W> : private detail::EncodeContextBase<W> {
  template <class, WriterConcept>
  friend struct EncodeContext;

  using base_type = detail::EncodeContextBase<W>;

  explicit EncodeContext(W& writer) noexcept;

  using base_type::writer;

  template <class T>
    requires(!std::same_as<T, void>)
  explicit(false) EncodeContext(EncodeContext<T, W>& other) noexcept;
};

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <std::size_t N>
struct MemberBits {
  std::array<std::uint64_t, (N + 63) / 64> words{};

  auto flag(std::size_t i) noexcept -> WriteFlag;

  auto operator[](std::size_t i) const noexcept -> bool;

  auto set(std::size_t i) noexcept -> void;
};

inline auto WriteFlag::test() const noexcept -> bool {
  return word && (*word & mask);
}

inline auto WriteFlag::set() const noexcept -> void {
  if (word) *word |= mask;
}

template <std::size_t N>
inline auto MemberBits<N>::flag(std::size_t i) noexcept -> WriteFlag {
  return {.word = &words[i / 64], .mask = std::uint64_t{1} << (i % 64)};
}

template <std::size_t N>
inline auto MemberBits<N>::operator[](std::size_t i) const noexcept -> bool {
  return (words[i / 64] >> (i % 64)) & 1;
}

template <std::size_t N>
inline auto MemberBits<N>::set(std::size_t i) noexcept -> void {
  flag(i).set();
}

template <ReaderConcept R>
inline DecodeContextBase<R>::DecodeContextBase(R& reader,
                                               reader_state_type& state) noexcept
    : reader_(reader), reader_state_(state) {}

template <ReaderConcept R>

inline auto DecodeContextBase<R>::reader() noexcept -> R& {
  return reader_.get();
}

template <ReaderConcept R>

inline auto DecodeContextBase<R>::reader() const noexcept -> const R& {
  return reader_.get();
}

template <ReaderConcept R>

inline auto DecodeContextBase<R>::reader_state() noexcept -> reader_state_type& {
  return reader_state_.get();
}

template <ReaderConcept R>

inline auto DecodeContextBase<R>::reader_state() const noexcept
    -> const reader_state_type& {
  return reader_state_.get();
}

template <ReaderConcept R>

inline auto DecodeContextBase<R>::input() const noexcept -> BytesView {
  return reader().input(reader_state());
}

}  // namespace hosq::detail

namespace hosq {

template <class T, ReaderConcept R, TryPhase Phase>
inline DecodeContext<T, R, Phase>::DecodeContext(T& value, R& reader,
                                                 reader_state_type& state,
                                                 detail::WriteFlag flag) noexcept
    : base_type(reader, state), elem_(value), flag_(flag) {}

template <class T, ReaderConcept R, TryPhase Phase>
template <TryPhase OtherPhase>
  requires(Phase == OtherPhase)
DecodeContext<T, R, Phase>::DecodeContext(
    T& value, DecodeContext<void, R, OtherPhase>& other) noexcept
    : base_type(other.reader(), other.reader_state()), elem_(value) {}

template <class T, ReaderConcept R, TryPhase Phase>
template <TryPhase OtherPhase>
  requires(Phase == TryPhase::normal && OtherPhase == TryPhase::first)
DecodeContext<T, R, Phase>::DecodeContext(
    DecodeContext<T, R, OtherPhase>& other) noexcept
    : base_type(other.reader(), other.reader_state()),
      elem_(other.value()),
      flag_(other.write_flag()) {}

template <class T, ReaderConcept R, TryPhase Phase>

inline auto DecodeContext<T, R, Phase>::value() noexcept -> T& {
  return elem_.get();
}

template <class T, ReaderConcept R, TryPhase Phase>

inline auto DecodeContext<T, R, Phase>::value() const noexcept -> T& {
  return elem_.get();
}

template <class T, ReaderConcept R, TryPhase Phase>
inline auto DecodeContext<T, R, Phase>::write_flag() const noexcept
    -> detail::WriteFlag {
  // Standalone elements use the inline word. Members borrow their object's
  // bit.
  return flag_.word ? flag_ : detail::WriteFlag{.word = &flag_.mask, .mask = 1};
}

template <ReaderConcept R, TryPhase Phase>
inline DecodeContext<void, R, Phase>::DecodeContext(
    R& reader, reader_state_type& state) noexcept
    : base_type(reader, state) {}

template <ReaderConcept R, TryPhase Phase>
template <class T, TryPhase OtherPhase>
  requires(!std::same_as<T, void> &&
           (Phase == TryPhase::normal || OtherPhase == TryPhase::first))
DecodeContext<void, R, Phase>::DecodeContext(
    DecodeContext<T, R, OtherPhase>& other) noexcept
    : base_type(other.reader(), other.reader_state()) {}

template <ReaderConcept R, TryPhase Phase>
template <TryPhase OtherPhase>
  requires(Phase == TryPhase::normal && OtherPhase == TryPhase::first)
DecodeContext<void, R, Phase>::DecodeContext(
    DecodeContext<void, R, OtherPhase>& other) noexcept
    : base_type(other.reader(), other.reader_state()) {}

}  // namespace hosq

namespace hosq::detail {

template <WriterConcept W>
inline EncodeContextBase<W>::EncodeContextBase(W& writer) noexcept
    : writer_(writer) {}

template <WriterConcept W>

inline auto EncodeContextBase<W>::writer() noexcept -> W& {
  return writer_.get();
}

template <WriterConcept W>

inline auto EncodeContextBase<W>::writer() const noexcept -> W& {
  return writer_.get();
}

}  // namespace hosq::detail

namespace hosq {

template <class T, WriterConcept W>
inline EncodeContext<T, W>::EncodeContext(T& value, W& writer) noexcept
    : detail::EncodeContextBase<W>(writer), arg_(value) {}

template <class T, WriterConcept W>

inline auto EncodeContext<T, W>::arg() noexcept -> T& {
  return arg_.get();
}

template <class T, WriterConcept W>

inline auto EncodeContext<T, W>::arg() const noexcept -> T& {
  return arg_.get();
}

template <WriterConcept W>
inline EncodeContext<void, W>::EncodeContext(W& writer) noexcept
    : base_type(writer) {}

template <WriterConcept W>
template <class T>
  requires(!std::same_as<T, void>)
EncodeContext<void, W>::EncodeContext(EncodeContext<T, W>& other) noexcept
    : base_type(other.writer()) {}

}  // namespace hosq
