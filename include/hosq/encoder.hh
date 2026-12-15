#pragma once

#include <concepts>
#include <cstddef>
#include <functional>
#include <string>
#include <tuple>
#include <type_traits>

#include "hosq/context.hh"
#include "hosq/detail/as_tuple.hh"
#include "hosq/detail/compiler.hh"
#include "hosq/detail/native_encode.hh"
#include "hosq/detail/type_traits.hh"
#include "hosq/entry.hh"
#include "hosq/error.hh"
#include "hosq/pipeline_util.hh"
#include "hosq/token.hh"
#include "hosq/writer_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

/// Write one document using a writer constructed on the supplied buffer.
template <WriterConcept W, class T>
  requires std::constructible_from<W, std::string&> &&
           detail::DecoderAcceptableT<T>
[[nodiscard]] auto dump(const T& value, std::string& output) -> Error;

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq {
namespace detail {

template <class W>
class Encoder;

template <WriterConcept W>
class Encoder<W> {
 public:
  Encoder(const Encoder&) = delete;
  Encoder(Encoder&&) = delete;
  auto operator=(const Encoder&) -> Encoder& = delete;
  auto operator=(Encoder&&) -> Encoder& = delete;

  explicit Encoder(W& writer);

  ~Encoder() = default;

  template <class T>
    requires(detail::DecoderAcceptableT<T>)
  [[nodiscard]]
  auto encode(const T& t) -> bool;

  template <class T>
    requires(detail::DecoderAcceptableT<T>)
  [[nodiscard]]
  static auto encode_to_writer(const T& t, W& writer) -> bool;

 private:
  [[nodiscard]]
  HOSQ_ALWAYS_INLINE constexpr auto writer() -> W&;

  template <class T>
    requires(detail::DecoderAcceptableT<T>)
  [[nodiscard]]
  HOSQ_ALWAYS_INLINE auto encode_value(const T& t) -> bool;

  template <detail::ElemT T>
  [[nodiscard]]
  HOSQ_ALWAYS_INLINE auto encode_element(const T& t) -> bool;

  template <class T>
    requires(detail::ObjectSchemaT<T> || detail::AsElemTupleT<T>)
  [[nodiscard]]
  HOSQ_ALWAYS_INLINE auto encode_as_tuple(const T& t) -> bool;

  template <class Entry>
    requires(detail::EntryT<std::remove_cvref_t<Entry>>)
  [[nodiscard]]
  HOSQ_ALWAYS_INLINE auto encode_one_member(const Entry& entry,
                                            std::size_t ordinal) -> bool;

  template <class Entry>
    requires(detail::EntryT<std::remove_cvref_t<Entry>>)
  [[nodiscard]]
  HOSQ_ALWAYS_INLINE auto encode_entry_key(const Entry& entry) -> bool;

  template <class Entry>
    requires(detail::EntryT<std::remove_cvref_t<Entry>>)
  [[nodiscard]]
  HOSQ_ALWAYS_INLINE auto encode_entry_value(const Entry& entry) -> bool;

  std::reference_wrapper<W> writer_ref_;
};

template <WriterConcept W>
inline Encoder<W>::Encoder(W& writer) : writer_ref_(writer) {}

template <WriterConcept W>
template <class T>
  requires(detail::DecoderAcceptableT<T>)

auto Encoder<W>::encode(const T& t) -> bool {
  if constexpr (::hosq::detail::use_fast_paths && requires {
                  ::hosq::writer_traits_t<W>::try_encode_document(writer(), t);
                }) {
    if (::hosq::writer_traits_t<W>::try_encode_document(writer(), t)) {
      return !::hosq::detail::writer_error(writer()).has_error();
    }
  }
  if (!encode_value(t)) {
    return false;
  }

  (void)writer().write(WriteRequest{
      .length = 0,
      .type = TokenType::End,
      .context = 0,
  });
  return !::hosq::detail::writer_error(writer()).has_error();
}

template <WriterConcept W>
template <class T>
  requires(detail::DecoderAcceptableT<T>)

auto Encoder<W>::encode_to_writer(const T& t, W& writer) -> bool {
  Encoder encoder{writer};
  return encoder.encode_value(t);
}

template <WriterConcept W>

HOSQ_ALWAYS_INLINE constexpr auto Encoder<W>::writer() -> W& {
  return writer_ref_.get();
}

template <WriterConcept W>
template <class T>
  requires(detail::DecoderAcceptableT<T>)

HOSQ_ALWAYS_INLINE auto Encoder<W>::encode_value(const T& t) -> bool {
  if constexpr (detail::ElemT<T>) {
    return encode_element(t);
  } else {
    return encode_as_tuple(t);
  }
}

template <WriterConcept W>
template <detail::ElemT T>

HOSQ_ALWAYS_INLINE auto Encoder<W>::encode_element(const T& t) -> bool {
  using Elem = std::remove_cvref_t<T>;
  if constexpr (std::same_as<typename Elem::encoder_type,
                             std::remove_cvref_t<decltype(noop_encoder)>>) {
    return detail::encode_error(
        writer(), ErrorCode::unsupported_type,
        "noop_encoder is reader-only; provide an encoder pipeline");
  } else {
    using Storage = typename Elem::storage_type;
    auto& value = const_cast<Storage&>(t.value());  // NOLINT
    EncodeContext<Storage, W> ctx{value, writer()};
    t.encode(ctx);
    return !::hosq::detail::writer_error(writer()).has_error();
  }
}

template <WriterConcept W>
template <class T>
  requires(detail::ObjectSchemaT<T> || detail::AsElemTupleT<T>)

HOSQ_ALWAYS_INLINE auto Encoder<W>::encode_as_tuple(const T& t) -> bool {
  constexpr bool object = detail::ObjectSchemaT<T>;
  (void)writer().write(WriteRequest{
      .length = 0,
      .type = object ? TokenType::ObjectBegin : TokenType::ArrayBegin,
      .context = 0,
  });
  if (::hosq::detail::writer_error(writer()).has_error()) {
    return false;
  }

  std::size_t ordinal = 0;
  auto child = [&](const auto& entry) -> auto {
    using F = std::remove_cvref_t<decltype(entry)>;
    if constexpr (object && detail::CollectedEntryT<F>) {
      using Mapping = typename F::member_encoder;
      if constexpr (detail::IsOmitAbsentField<F>::value)
        return !*entry || Mapping::write_members(**entry, writer(), ordinal);
      else
        return Mapping::write_members(*entry, writer(), ordinal);
    } else if constexpr (object)
      return encode_one_member(entry, ordinal++);
    else {
      const auto index = ordinal++;
      return hosq::encode_at(
          writer(), [&]() -> auto { return PathSegment::element(index); },
          [&]() -> auto { return encode_value(entry); });
    }
  };
  const bool ok = std::apply(
      [&](const auto&... entry) -> auto { return (child(entry) && ...); },
      hosq::detail::as_tuple(t));
  if (!ok) {
    return false;
  }

  (void)writer().write(WriteRequest{
      .length = 0,
      .type = object ? TokenType::ObjectEnd : TokenType::ArrayEnd,
      .context = 0,
  });
  return !::hosq::detail::writer_error(writer()).has_error();
}

template <WriterConcept W>
template <class Entry>
  requires(detail::EntryT<std::remove_cvref_t<Entry>>)

HOSQ_ALWAYS_INLINE auto Encoder<W>::encode_one_member(const Entry& entry,
                                                      std::size_t ordinal)
    -> bool {
  if constexpr (detail::IsOmitAbsentField<Entry>::value) {
    if (!(*entry).has_value()) return true;
  }
  auto key = [&]() -> auto { return encode_entry_key(entry); };
  auto value = [&]() -> auto { return encode_entry_value(entry); };
  if constexpr (detail::ConstKeyEntryT<Entry>) {
    return hosq::encode_at(
        writer(), [&]() -> auto { return PathSegment::field(hosq::key(entry)); },
        [&]() -> auto { return key() && value(); });
  } else {
    return detail::encode_mapping_member(
        writer(), ordinal,
        [&]() -> auto {
          return detail::encoded_key_segment<typename Entry::key_type, W>(
              hosq::key(entry), ordinal);
        },
        key, value);
  }
}

template <WriterConcept W>
template <class Entry>
  requires(detail::EntryT<std::remove_cvref_t<Entry>>)

HOSQ_ALWAYS_INLINE auto Encoder<W>::encode_entry_key(const Entry& entry)
    -> bool {
  if constexpr (detail::ConstKeyEntryT<Entry>) {
    static constexpr auto name = std::remove_cvref_t<Entry>::key_literal;
    if constexpr (requires {
                    ext::EncodeValue<W>{}.template key<name>(writer());
                  })
      return ext::EncodeValue<W>{}.template key<name>(writer());
    else
      return ext::EncodeValue<W>{}(name.view(), writer());
  } else {
    return encode_element(::hosq::detail::EntryAccess::key_elem(entry));
  }
}

template <WriterConcept W>
template <class Entry>
  requires(detail::EntryT<std::remove_cvref_t<Entry>>)

HOSQ_ALWAYS_INLINE auto Encoder<W>::encode_entry_value(const Entry& entry)
    -> bool {
  return encode_element(::hosq::detail::EntryAccess::value_elem(entry));
}

template <WriterConcept W, class T>
  requires(detail::DecoderAcceptableT<T>)
[[nodiscard]] auto dump_to_writer(const T& t, W& writer) -> Error {
  detail::Encoder<W> encoder{writer};
  if (!encoder.encode(t)) return detail::dump_error(writer);
  return Error::ok();
}

}  // namespace detail

template <WriterConcept W, class T>
  requires std::constructible_from<W, std::string&> &&
           detail::DecoderAcceptableT<T>
auto dump(const T& value, std::string& output) -> Error {
  W writer(output);
  return detail::dump_to_writer(value, writer);
}

}  // namespace hosq
