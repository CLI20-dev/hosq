#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <concepts>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include "hosq/context.hh"
#include "hosq/decode_outcome.hh"
#include "hosq/detail/as_tuple.hh"
#include "hosq/detail/compiler.hh"
#include "hosq/detail/error_path.hh"
#include "hosq/detail/type_traits.hh"
#include "hosq/entry.hh"
#include "hosq/meta_match.hh"
#include "hosq/pipeline/decode.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/reader_base.hh"

namespace hosq {

struct DecodeOptions {
  // Locate the error in the input with a separate Reader traversal. Successful
  // decoding never collects a path; disabling this skips the diagnostic pass.
  // Readers declaring zero_allocation_reader never build an owning path.
  bool error_path = true;
};

template <class R>
class Decoder {
  static_assert(ReaderConcept<R>, "Decoder requires a ReaderConcept");
};

template <ReaderConcept R>
class Decoder<R> {
 public:
  Decoder(const Decoder&) = delete;
  Decoder(Decoder&&) = delete;
  auto operator=(const Decoder&) -> Decoder& = delete;
  auto operator=(Decoder&&) -> Decoder& = delete;
  Decoder() = default;
  ~Decoder() = default;

  using reader_type = R;
  using input_type = typename reader_type::input_type;
  using reader_state_type = typename reader_type::state_type;

  template <class T>
    requires detail::RequiredDecoderAcceptableT<T>
  [[nodiscard]]
  auto decode(T& t, input_type input, DecodeOptions options = {}) -> Error {
    reader_.reset(reader_state_, input);
    return decode_prepared(t, options);
  }

  /// Decode one complete document, including validation of the input suffix.
  /// decode() retains its legacy contract for cursor-observing pipelines.
  template <class T>
    requires detail::RequiredDecoderAcceptableT<T>
  [[nodiscard]]
  auto decode_document(T& t, input_type input, DecodeOptions options = {})
      -> Error {
    // A backend may prepare a shape-specialized cursor before ordinary
    // dispatch. Declining the fast path always resets with the normal reader.
    const auto result = [&]() -> Error {
      if constexpr (requires {
                      {
                        ext::EntryInput<R>{}.template prepare_document<T>(
                            reader_, reader_state_, input)
                      } -> std::same_as<bool>;
                    }) {
        if (ext::EntryInput<R>{}.template prepare_document<T>(
                reader_, reader_state_, input))
          return decode_prepared(t, options);
      }
      return decode(t, input, options);
    }();
    if (result) return result;
    // Nested decoding stops on the decoded value's last token.
    if (!hosq::next_token<Expect::document_end>(reader_, reader_state_))
      return with_error_path(reader_.error(reader_state_), reader_,
                             reader_state_, options);
    const auto& token = reader_.current_token(reader_state_);
    if (token.type != TokenType::End)
      return Error{ErrorCode::trailing_data, token.offset,
                   "expected end of document after decoded value"};
    return reader_.error(reader_state_);
  }

  template <detail::ElemT T, TryPhase Phase = TryPhase::normal>
  [[nodiscard]]
  static auto make_decode_context(T& t, R& reader, reader_state_type& state) {
    return DecodeContext<typename T::storage_type, R, Phase>{t.storage(), reader,
                                                             state};
  }

  template <class T>
    requires detail::RequiredDecoderAcceptableT<T>
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_nested(T& t, reader_type& reader,
                                               reader_state_type& reader_state,
                                               DecodeOptions options = {})
      -> Error {
    if (detail::reader_error(reader, reader_state))
      return reader.error(reader_state);
    if (decode_value(t, reader, reader_state)) [[unlikely]]
      return with_error_path(reader.error(reader_state), reader, reader_state,
                             options);
    return Error::ok();
  }

 private:
  template <class T>
  auto decode_prepared(T& t, DecodeOptions options) -> Error {
    if (detail::reader_error(reader_, reader_state_))
      return reader_.error(reader_state_);
    if (!hosq::next_token<ReadPosition::value>(reader_, reader_state_))
        [[unlikely]] {
      return with_error_path(reader_.error(reader_state_), reader_,
                             reader_state_, options);
    }
    return decode_nested(t, reader_, reader_state_, options);
  }

  template <class>
  friend class Decoder;
  template <class T>
    requires ::hosq::detail::DecoderAcceptableT<T>
  friend struct decode::detail::ToImpl;

  // Nested pipelines use the ordinary traversal. Only the public decoding
  // boundary diagnoses a failure, after all user processing has stopped.
  template <class T>
    requires detail::RequiredDecoderAcceptableT<T>
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_value(T& t, reader_type& reader,
                                              reader_state_type& reader_state)
      -> detail::ErrorState {
    if (const auto error = detail::reader_error(reader, reader_state); error)
      return error;
    return ext::ReaderDispatch<R>{}(reader, reader_state, [&](auto* active) HOSQ_ALWAYS_INLINE_ATTR {
      using Active = std::remove_pointer_t<decltype(active)>;
      if constexpr (std::same_as<Active, R>) {
        return decode_impl(t, *active, reader_state);
      } else {
        return Decoder<Active>::decode_value(t, *active, reader_state);
      }
    });
  }

 private:
  static auto with_error_path(Error error, reader_type& reader,
                              reader_state_type& state, DecodeOptions options)
      -> Error {
    constexpr bool builds_path = [] {
      if constexpr (requires { typename std::bool_constant<R::zero_allocation_reader>; })
        return !R::zero_allocation_reader;
      else
        return true;
    }();
    if constexpr (builds_path && std::default_initializable<R> &&
                  std::constructible_from<input_type, std::string_view>) {
      if (error && options.error_path && error.path.empty())
        error.path = detail::locate_error_path<R>(
            input_type{reader.input(state).as_string_view()}, error.offset);
    }
    return error;
  }

  template <detail::ElemT T>
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_impl(T& t, reader_type& reader,
                                             reader_state_type& reader_state)
      -> detail::ErrorState {
    auto ctx = make_decode_context(t, reader, reader_state);
    return detail::invoke_required_decode(t, ctx);
  }

  template <detail::AsElemTupleT T>
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_impl(T& t, reader_type& reader,
                                             reader_state_type& reader_state)
      -> detail::ErrorState {
    if (reader.current_token(reader_state).type != TokenType::ArrayBegin)
        [[unlikely]] {
      return detail::fail_reader(
          reader, reader_state,
          detail::ErrorInfo{
              .code = ErrorCode::type_mismatch,
              .offset = reader.current_token(reader_state).offset,
              .detail = "expected array while decoding tuple",
          });
    }
    std::apply(
        [&](auto&... elem) HOSQ_ALWAYS_INLINE_ATTR -> void {
          ([&]() HOSQ_ALWAYS_INLINE_ATTR -> bool {
            if (!hosq::next_token<Expect::next_element_or_end>(
                    reader, reader_state)) [[unlikely]] {
              return false;
            }
            auto ctx = make_decode_context(elem, reader, reader_state);
            (void)detail::invoke_required_decode(elem, ctx);
            // If decode puts the reader into an error state, subsequent
            // next_token() is a noop and the error is reported below.
            return true;
          }() && ...);
        },
        detail::as_tuple(t));
    if (!hosq::next_token<Expect::next_element_or_end>(reader, reader_state))
        [[unlikely]] {
      return detail::reader_error(reader, reader_state);
    }
    const auto& tok = reader.current_token(reader_state);
    if (tok.type != TokenType::ArrayEnd) [[unlikely]] {
      return detail::fail_reader(
          reader, reader_state,
          detail::ErrorInfo{
              .code = ErrorCode::size_mismatch,
              .offset = tok.offset,
              .detail = "tuple has fewer elements than input array",
          });
    }
    return detail::ErrorState::ok();
  }

  template <detail::EntryT T, class ReaderT, class StateT>
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto read_entry_key(T& t, ReaderT& reader,
                                                StateT& reader_state) -> bool {
    if (!hosq::next_token<Expect::next_member_or_end>(reader, reader_state))
        [[unlikely]] {
      return false;
    }
    if constexpr (detail::ConstKeyEntryT<T>) {
      const DecodeContext<void, ReaderT> key_ctx{reader, reader_state};
      auto scan_key = [&]() -> std::string_view {
        return (scan::scalar | decode::string_view).invoke(key_ctx);
      };
      auto handlers = [] {
        if constexpr (detail::has_field_aliases_v<T>) {
          using RawT = std::remove_cvref_t<T>;
          constexpr auto& aliases = detail::FieldAliases<RawT>::literals;
          return [&]<std::size_t... A>(std::index_sequence<A...>) {
            return std::tuple{
                meta::make_handler<T::key_literal>([] {}),
                meta::make_handler<std::get<A>(aliases)>([] {})...};
          }(std::make_index_sequence<detail::FieldAliases<RawT>::count>{});
        } else {
          return std::tuple{meta::make_handler<T::key_literal>([] {})};
        }
      }();
      bool matched;
      if constexpr (requires {
                      reader.match_const_key(reader_state, handlers, scan_key,
                                             std::false_type{});
                    }) {
        matched = reader.match_const_key(reader_state, handlers, scan_key,
                                         std::false_type{});
      } else {
        matched = meta::match(scan_key(), handlers);
      }
      if (!matched) {
        if (detail::reader_error(reader, reader_state).is_ok()) {
          detail::report_reader_error(
              reader, reader_state,
              detail::ErrorInfo{
                  .code = ErrorCode::unknown_member,
                  .offset = reader.current_token(reader_state).offset,
                  .detail = "expected declared constant key"});
        }
        return false;
      }
      if (!hosq::next_token<ReadPosition::member_value>(reader, reader_state))
          [[unlikely]]
        return false;
    } else {
      auto key_ctx = make_decode_context(
          ::hosq::detail::EntryAccess::key_elem(t), reader, reader_state);
      (void)detail::invoke_required_decode(
          ::hosq::detail::EntryAccess::key_elem(t), key_ctx);
      if (!hosq::next_token<Expect::member_value>(reader, reader_state))
          [[unlikely]]
        return false;
    }
    return true;
  }

  template <bool ColdFallback = false, detail::EntryT T, class ReaderT,
            class StateT>
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_entry(T& t, ReaderT& reader,
                                              StateT& reader_state) -> bool {
    if constexpr (!ColdFallback && detail::ConstKeyEntryT<T> &&
                  !detail::has_field_aliases_v<T> && requires {
                    ext::EntryInput<ReaderT>{}.template decode<T::key_literal>(
                        ::hosq::detail::EntryAccess::value_elem(t), reader,
                        reader_state);
                  }) {
      if (ext::EntryInput<ReaderT>{}.template decode<T::key_literal>(
              ::hosq::detail::EntryAccess::value_elem(t), reader, reader_state))
        return true;
    }
    bool ready = false;
    if constexpr (!ColdFallback && detail::ConstKeyEntryT<T> &&
                  !detail::has_field_aliases_v<T>) {
      if constexpr (requires {
                      reader.template try_read_const_member<T::key_literal>(
                          reader_state);
                    }) {
        ready =
            reader.template try_read_const_member<T::key_literal>(reader_state);
      }
    }
    if (!ready && !read_entry_key(t, reader, reader_state)) return false;
    auto value_ctx = make_decode_context(
        ::hosq::detail::EntryAccess::value_elem(t), reader, reader_state);
    (void)detail::invoke_required_decode(
        ::hosq::detail::EntryAccess::value_elem(t), value_ctx);
    return true;
  }

  template <detail::AsEntryTupleT T>
    requires(!detail::AsNamedEntryTupleT<T> || detail::fixed_key_order_v<T>)
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_impl(T& t, reader_type& reader,
                                             reader_state_type& reader_state)
      -> detail::ErrorState {
    if (reader.current_token(reader_state).type != TokenType::ObjectBegin)
        [[unlikely]] {
      return detail::fail_reader(
          reader, reader_state,
          detail::ErrorInfo{
              .code = ErrorCode::type_mismatch,
              .offset = reader.current_token(reader_state).offset,
              .detail = "expected object while decoding entry tuple",
          });
    }
    auto tuple = detail::as_tuple(t);
    auto fallback = [&](auto& entry) -> bool {
      return decode_entry<true>(entry, reader, reader_state);
    };
    if constexpr (!detail::tuple_has_aliases_v<decltype(tuple)> && requires {
                    ext::EntryInput<reader_type>{}.decode_ordered_entries(
                        tuple, reader, reader_state, fallback);
                  }) {
      if (ext::EntryInput<reader_type>{}.decode_ordered_entries(
              tuple, reader, reader_state, fallback)) [[likely]] {
        return detail::ErrorState::ok();
      }
    } else {
      [&]<std::size_t... I>(std::index_sequence<I...>) HOSQ_ALWAYS_INLINE_ATTR
          -> void {
        // The && fold evaluates entries left-to-right and stops at the first
        // failed decode. If decode puts the reader into an error state,
        // subsequent next_token() is a noop and the error is reported below.
        (void)(decode_entry(std::get<I>(tuple), reader, reader_state) && ...);
      }(std::make_index_sequence<
              std::tuple_size_v<std::remove_cvref_t<decltype(tuple)>>>{});
    }
    if (!hosq::next_token<Expect::next_member_or_end>(reader, reader_state))
        [[unlikely]] {
      return detail::reader_error(reader, reader_state);
    }
    if (reader.current_token(reader_state).type != TokenType::ObjectEnd)
        [[unlikely]] {
      return detail::fail_reader(
          reader, reader_state,
          detail::ErrorInfo{
              .code = ErrorCode::size_mismatch,
              .offset = reader.current_token(reader_state).offset,
              .detail = "entry tuple has fewer members than input object",
          });
    }
    return detail::ErrorState::ok();
  }

  template <StringLiteral Key>
  static constexpr auto missing_key_message = [] {
    constexpr std::string_view text = "missing required object member: ";
    std::array<char, text.size() + Key.size()> result{};
    auto pos = std::copy(text.begin(), text.end(), result.begin());
    (void)std::copy(Key.value.begin(), Key.value.end() - 1, pos);
    return result;
  }();

  template <class Tuple, std::size_t N, std::size_t... I>
  static auto check_required_members(const std::bitset<N>& seen,
                                     reader_type& reader,
                                     reader_state_type& state,
                                     std::index_sequence<I...>)
      -> detail::ErrorState {
    std::string_view missing;
    const bool all = ((detail::IsOptionalField<std::remove_cvref_t<
                           std::tuple_element_t<I, Tuple>>>::value ||
                       seen[I] ||
                       ([&] {
                          constexpr auto& message = missing_key_message<
                              std::remove_cvref_t<std::tuple_element_t<I, Tuple>>::key_literal>;
                          missing = {message.data(), message.size()};
                       }(), false)) &&
                      ...);
    if (all) return detail::ErrorState::ok();
    return detail::fail_reader(
        reader, state,
        detail::ErrorInfo{.code = ErrorCode::missing_required,
                          .offset = reader.current_token(state).offset,
                          .detail = missing});
  }

  template <class Field, class Fn, std::size_t... A>
  static auto named_field_handlers(Fn fn, std::index_sequence<A...>) {
    constexpr auto& aliases = detail::FieldAliases<Field>::literals;
    return std::tuple{meta::make_handler<Field::key_literal>(fn),
                      meta::make_handler<std::get<A>(aliases)>(fn)...};
  }

  template <bool Fixed, class Tuple, std::size_t... I>
  [[gnu::noinline]] static auto read_named_members(
      Tuple& fields, reader_type& reader, reader_state_type& state,
      std::bitset<sizeof...(I)>& seen, std::index_sequence<I...>)
      -> detail::ErrorState {
    constexpr auto index = std::index_sequence<I...>{};
    [[maybe_unused]] std::size_t next_index = 0;
    auto read_field = [&]<std::size_t J>() {
      if constexpr (Fixed) {
        // Optional members can be skipped, but present members must still
        // be in declaration order.
        if (J < next_index) {
          detail::report_reader_error(
              reader, state,
              detail::ErrorInfo{
                  .code = ErrorCode::unknown_member,
                  .offset = reader.current_token(state).offset,
                  .detail = "object member is out of declaration order"});
          return;
        }
        next_index = J + 1;
      }
      auto& value = detail::EntryAccess::value_elem(std::get<J>(fields));
      if constexpr (requires {
                      ext::EntryInput<R>{}.decode_named_match(value, reader,
                                                              state);
                    }) {
        if (ext::EntryInput<R>{}.decode_named_match(value, reader, state)) {
          if (!detail::reader_error(reader, state)) seen.set(J);
          return;
        }
      }
      if (!hosq::next_token<Expect::member_value>(reader, state)) return;
      auto context = make_decode_context(value, reader, state);
      if (!detail::invoke_required_decode(value, context)) seen.set(J);
    };
    auto make_handlers = [&]<std::size_t J>() {
      using Field = std::remove_cvref_t<std::tuple_element_t<J, Tuple>>;
      return named_field_handlers<Field>(
          [&] { read_field.template operator()<J>(); },
          std::make_index_sequence<detail::FieldAliases<Field>::count>{});
    };
    auto handlers = std::tuple_cat(make_handlers.template operator()<I>()...);
    const DecodeContext<void, R> context{reader, state};
    auto scan_key = [&]() -> std::string_view {
      return (scan::scalar | decode::string_view).invoke(context);
    };
    for (;;) {
      if (!hosq::next_token<Expect::next_member_or_end>(reader, state))
        return detail::reader_error(reader, state);
      const auto& tok = reader.current_token(state);
      if (tok.type == TokenType::ObjectEnd)
        return check_required_members<Tuple>(seen, reader, state, index);
      const bool matched = [&] {
        if constexpr (requires {
                        reader.match_const_key(state, handlers, scan_key,
                                               std::false_type{});
                      })
          return reader.match_const_key(state, handlers, scan_key,
                                        std::false_type{});
        else
          return meta::match(scan_key(), handlers);
      }();
      if (const auto error = detail::reader_error(reader, state); error)
        return error;
      if (!matched)
        return detail::fail_reader(
            reader, state,
            detail::ErrorInfo{
                .code = ErrorCode::unknown_member,
                .offset = reader.current_token(state).offset,
                .detail = "no declared key matches object member"});
    }
  }

  template <bool Fixed, class Fields>
  static HOSQ_ALWAYS_INLINE auto read_named_remainder(Fields& fields,
                                                      reader_type& reader,
                                                      reader_state_type& state,
                                                      std::size_t prefix)
      -> detail::ErrorState {
    constexpr auto count = std::tuple_size_v<Fields>;
    constexpr auto index = std::make_index_sequence<count>{};
    std::bitset<count> seen;
    for (std::size_t i = 0; i < prefix; ++i) seen.set(i);
    auto mark = [&](std::size_t member) { seen.set(member); };
    if constexpr (!Fixed && !detail::tuple_has_aliases_v<Fields> && requires {
                    {
                      ext::EntryInput<R>{}
                          .template decode_projection_members<false>(
                              fields, reader, state, mark)
                    } -> std::same_as<bool>;
                  }) {
      if (ext::EntryInput<R>{}.template decode_projection_members<false>(
              fields, reader, state, mark))
        return check_required_members<Fields>(seen, reader, state, index);
      if (const auto error = detail::reader_error(reader, state); error)
        return error;
    }
    return read_named_members<Fixed>(fields, reader, state, seen, index);
  }

  template <class Fields>
  [[gnu::noinline]] static auto read_named_suffix(Fields& fields,
                                                  reader_type& reader,
                                                  reader_state_type& state,
                                                  std::size_t prefix)
      -> detail::ErrorState {
    return read_named_remainder<false>(fields, reader, state, prefix);
  }

  template <detail::AsNamedEntryTupleT T>
    requires(!detail::fixed_key_order_v<T> || !detail::AsEntryTupleT<T>)
  [[nodiscard]] static HOSQ_ALWAYS_INLINE auto decode_impl(
      T& object, reader_type& reader, reader_state_type& state)
      -> detail::ErrorState {
    const auto& tok = reader.current_token(state);
    if (tok.type != TokenType::ObjectBegin) [[unlikely]]
      return detail::fail_reader(
          reader, state,
          detail::ErrorInfo{.code = ErrorCode::type_mismatch,
                            .offset = tok.offset,
                            .detail = "expected object for named fields"});
    auto fields = detail::as_tuple(object);
    using Fields = decltype(fields);
    // A known ordered prefix is valid even for a schema that permits any
    // order. Process that prefix directly and dispatch only the rest by key.
    std::size_t prefix = 0;
    auto stop_at_miss = [](auto&) { return false; };
    if constexpr (!detail::fixed_key_order_v<T> &&
                  !detail::tuple_has_aliases_v<Fields> && requires {
                    ext::EntryInput<R>{}.decode_ordered_entries(
                        fields, reader, state, stop_at_miss, &prefix);
                  }) {
      if (ext::EntryInput<R>{}.decode_ordered_entries(
              fields, reader, state, stop_at_miss, &prefix)) [[likely]]
        return detail::ErrorState::ok();
      // Keep the unordered matcher out of the ordered object's hot code.
      return read_named_suffix(fields, reader, state, prefix);
    } else {
      return read_named_remainder<detail::fixed_key_order_v<T>>(fields, reader,
                                                                state, 0);
    }
  }

  template <detail::AsTryElemTupleT T>
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_impl(T& t, reader_type& reader,
                                             reader_state_type& reader_state)
      -> detail::ErrorState {
    if (detail::reader_error(reader, reader_state))
      return detail::reader_error(reader, reader_state);
    const auto& tok = reader.current_token(reader_state);
    if (tok.type != TokenType::ArrayBegin) [[unlikely]] {
      return detail::fail_reader(
          reader, reader_state,
          detail::ErrorInfo{
              .code = ErrorCode::type_mismatch,
              .offset = tok.offset,
              .detail = "expected array while decoding try tuple",
          });
    }
    auto tuple = detail::as_tuple(t);
    constexpr auto tuple_size =
        std::tuple_size_v<std::remove_cvref_t<decltype(tuple)>>;
    bool matched = true;
    while (matched) [[likely]] {
      if (!hosq::next_token<Expect::next_element_or_end>(reader, reader_state))
          [[unlikely]] {
        return detail::reader_error(reader, reader_state);
      }
      const auto& tok = reader.current_token(reader_state);
      if (tok.type == TokenType::ArrayEnd) {
        return detail::ErrorState::ok();
      }
      matched = [&]<size_t... I>(auto& tuple, std::index_sequence<I...>)
                    HOSQ_ALWAYS_INLINE_ATTR -> bool {
        // A hard reader error stops dispatch even when the terminal rejects.
        return (
            ([&]() HOSQ_ALWAYS_INLINE_ATTR -> bool {
              auto& elem = std::get<I>(tuple);
              using elem_type = std::remove_cvref_t<decltype(elem)>;
              using base_type = detail::try_base_t<elem_type>;
              auto ctx =
                  make_decode_context<base_type, I == 0 ? TryPhase::first
                                                        : TryPhase::normal>(
                      elem, reader, reader_state);
              using context_type = decltype(ctx);
              constexpr bool const_decodable =
                  elem_type::template decoder_const_invokable<context_type>;
              using result_type =
                  decode_raw_result_t<const_decodable, elem_type, context_type>;
              if constexpr (const_decodable || std::same_as<result_type, void>) {
                const auto outcome = detail::invoke_decode(elem, ctx);
                return outcome.status != DecodeStatus::no_match;
              } else {
                auto checkpoint = reader_state.checkpoint();
                const auto token = reader.current_token(reader_state);
                const auto outcome = detail::invoke_decode(elem, ctx);
                if (outcome.status == DecodeStatus::no_match) {
                  rollback_try_candidate(reader, reader_state,
                                         std::move(checkpoint), token);
                  return false;
                }
                return true;
              }
            }() || detail::reader_error(reader, reader_state).has_error()) ||
            ...);
      }(tuple, std::make_index_sequence<tuple_size>{});
      if (detail::reader_error(reader, reader_state))
        return detail::reader_error(reader, reader_state);
    }
    return detail::fail_reader(
        reader, reader_state,
        detail::ErrorInfo{
            .code = ErrorCode::unknown_member,
            .offset = reader.current_token(reader_state).offset,
            .detail = "no try tuple candidate matched array element",
        });
  }

  template <bool IsConst, class Elem, class Context>
  struct decode_raw_result;

  template <class Elem, class Context>
  struct decode_raw_result<true, Elem, Context> {
    using type =
        decltype(std::declval<Elem&>().decode(std::declval<const Context&>()));
  };

  template <class Elem, class Context>
  struct decode_raw_result<false, Elem, Context> {
    using type =
        decltype(std::declval<Elem&>().decode(std::declval<Context&>()));
  };

  template <bool IsConst, class Elem, class Context>
  using decode_raw_result_t =
      typename decode_raw_result<IsConst, Elem, Context>::type;

  // Consuming candidates can cross into nested tokens. Some readers keep the
  // current token outside their checkpoint to cache lazy scalar scans.
  // Restore the initial token on a soft rejection, retaining cached lengths when
  // the candidate never left that token. Storage and hard errors are not
  // restored.
  static auto rollback_try_candidate(reader_type& reader,
                                     reader_state_type& reader_state,
                                     auto checkpoint, const Token& initial_token)
      -> void {
    reader_state.rollback(std::move(checkpoint));
    if constexpr (requires {
                    {
                      reader.current_token(reader_state)
                    } -> std::same_as<Token&>;
                  }) {
      if (detail::reader_error(reader, reader_state).is_ok()) {
        auto& token = reader.current_token(reader_state);
        if (token.offset != initial_token.offset ||
            token.type != initial_token.type ||
            token.context != initial_token.context)
          token = initial_token;
      }
    }
  }

  template <class... U>
  static auto decompose_const_key_entry_tuple_and_entry_tuple(
      std::tuple<U&...> tuple) {
    if constexpr ((detail::ConstKeyEntryT<detail::try_base_t<U>> && ...)) {
      return std::pair{tuple, std::tuple<>{}};
    } else {
      constexpr std::array<bool, sizeof...(U)> is_const_key{
          detail::ConstKeyEntryT<detail::try_base_t<U>>...};
      constexpr std::array<bool, sizeof...(U)> is_other_entry{
          (detail::EntryT<detail::try_base_t<U>> &&
           !detail::ConstKeyEntryT<detail::try_base_t<U>>)...};
      constexpr std::size_t const_count = [&] {
        std::size_t n = 0;
        for (bool b : is_const_key) n += b;
        return n;
      }();
      constexpr std::size_t other_count = [&] {
        std::size_t n = 0;
        for (bool b : is_other_entry) n += b;
        return n;
      }();
      constexpr auto const_indices = [&] {
        std::array<std::size_t, const_count> idx{};
        std::size_t out = 0;
        for (std::size_t i = 0; i < sizeof...(U); ++i) {
          if (is_const_key[i]) idx[out++] = i;
        }
        return idx;
      }();
      constexpr auto other_indices = [&] {
        std::array<std::size_t, other_count> idx{};
        std::size_t out = 0;
        for (std::size_t i = 0; i < sizeof...(U); ++i) {
          if (is_other_entry[i]) idx[out++] = i;
        }
        return idx;
      }();
      auto const_key_entries = [&]<std::size_t... I>(std::index_sequence<I...>) {
        return std::forward_as_tuple(std::get<const_indices[I]>(tuple)...);
      }(std::make_index_sequence<const_count>{});
      auto entries = [&]<std::size_t... I>(std::index_sequence<I...>) {
        return std::forward_as_tuple(std::get<other_indices[I]>(tuple)...);
      }(std::make_index_sequence<other_count>{});
      return std::pair{const_key_entries, entries};
    }
  }

  template <bool IsTry, class Value>
  static HOSQ_COLD_NOINLINE auto decode_constkey_value_cold(
      Value& value, reader_type& reader, reader_state_type& reader_state,
      bool& decoded) -> void {
    using value_storage_type = typename Value::storage_type;
    using value_context_type =
        DecodeContext<value_storage_type, R, TryPhase::first>;

    static constexpr bool value_is_const_decodable =
        Value::template decoder_const_invokable<value_context_type>;

    using value_raw_result_type =
        decode_raw_result_t<value_is_const_decodable, Value, value_context_type>;
    static_assert(IsTry || !detail::MatchResultT<value_raw_result_type>,
                  "field presence does not enable matching; use Try dispatch");

    if constexpr (detail::MatchResultT<value_raw_result_type>) {
      auto checkpoint = reader_state.checkpoint();
      const auto key_token = reader.current_token(reader_state);

      if (!hosq::next_token<ReadPosition::member_value>(reader, reader_state))
          [[unlikely]] {
        decoded = false;
        return;
      }

      auto value_ctx = make_decode_context<Value, TryPhase::first>(value, reader,
                                                                   reader_state);

      const auto outcome = detail::invoke_decode(value, value_ctx);
      if (outcome.status == DecodeStatus::no_match) {
        rollback_try_candidate(reader, reader_state, std::move(checkpoint),
                               key_token);
        decoded = false;
        return;
      }

      decoded = true;
      return;
    } else {
      if (!hosq::next_token<ReadPosition::member_value>(reader, reader_state))
          [[unlikely]] {
        decoded = false;
        return;
      }

      auto value_ctx = make_decode_context<Value, TryPhase::first>(value, reader,
                                                                   reader_state);

      (void)detail::invoke_decode(value, value_ctx);

      decoded = true;
      return;
    }
  }

  // Keep each handler's type dependent only on its own entry. A lambda
  // declared in match_try_constkey_entry_tuple embeds the entire schema tuple
  // in every handler type, multiplying GCC's debug information for wide schemas.
  template <auto KeyLiteral, bool ColdFallback = false, class TryEntry>
  static auto make_constkey_entry_handler(TryEntry& entry, reader_type& reader,
                                          reader_state_type& reader_state,
                                          bool& decoded) {
    if constexpr (ColdFallback) {
      return hosq::meta::make_handler<KeyLiteral>(
          [&entry, &reader, &reader_state, &decoded]() -> void {
            decode_constkey_value_cold<detail::TryT<TryEntry>>(
                ::hosq::detail::EntryAccess::value_elem(entry), reader,
                reader_state, decoded);
          });
    } else {
      return hosq::meta::make_handler<KeyLiteral>(
          [&entry, &reader, &reader_state,
           &decoded]() HOSQ_ALWAYS_INLINE_ATTR -> void {
            using try_entry_type = TryEntry;
            using entry_type = detail::try_base_t<try_entry_type>;
            using value_type = typename entry_type::value_type;
            using value_storage_type = typename value_type::storage_type;
            using value_context_type =
                DecodeContext<value_storage_type, R, TryPhase::first>;

            static constexpr bool value_is_const_decodable =
                value_type::template decoder_const_invokable<value_context_type>;

            using value_raw_result_type =
                decode_raw_result_t<value_is_const_decodable, value_type,
                                    value_context_type>;
            static_assert(
                detail::TryT<try_entry_type> ||
                    !detail::MatchResultT<value_raw_result_type>,
                "field presence does not enable matching; use Try dispatch");

            if constexpr (detail::MatchResultT<value_raw_result_type>) {
              auto checkpoint = reader_state.checkpoint();
              const auto key_token = reader.current_token(reader_state);

              if (!hosq::next_token<ReadPosition::member_value>(
                      reader, reader_state)) [[unlikely]] {
                decoded = false;
                return;
              }

              auto& value = ::hosq::detail::EntryAccess::value_elem(entry);
              auto value_ctx = make_decode_context<value_type, TryPhase::first>(
                  value, reader, reader_state);

              const auto outcome = detail::invoke_decode(value, value_ctx);
              if (outcome.status == DecodeStatus::no_match) {
                rollback_try_candidate(reader, reader_state,
                                       std::move(checkpoint), key_token);
                decoded = false;
                return;
              }

              decoded = true;
              return;
            } else {
              if constexpr (requires {
                              ext::EntryInput<R>{}
                                  .template decode_matched<KeyLiteral>(
                                      ::hosq::detail::EntryAccess::value_elem(
                                          entry),
                                      reader, reader_state);
                            }) {
                if (ext::EntryInput<R>{}.template decode_matched<KeyLiteral>(
                        ::hosq::detail::EntryAccess::value_elem(entry), reader,
                        reader_state)) {
                  decoded = true;
                  return;
                }
              }
              if (!hosq::next_token<ReadPosition::member_value>(
                      reader, reader_state)) [[unlikely]] {
                decoded = false;
                return;
              }

              auto& value = ::hosq::detail::EntryAccess::value_elem(entry);
              auto value_ctx = make_decode_context<value_type, TryPhase::first>(
                  value, reader, reader_state);

              (void)detail::invoke_decode(value, value_ctx);

              decoded = true;
              return;
            }
          });
    }
  }

  template <bool ColdFallback = false, class TryEntry>
  static auto make_constkey_entry_handlers(TryEntry& entry, reader_type& reader,
                                           reader_state_type& reader_state,
                                           bool& decoded) {
    using RawTry = std::remove_cvref_t<TryEntry>;
    using Entry = detail::try_base_t<RawTry>;
    constexpr auto& aliases = detail::FieldAliases<RawTry>::literals;
    return [&]<std::size_t... A>(std::index_sequence<A...>) {
      return std::tuple{
          make_constkey_entry_handler<Entry::key_literal, ColdFallback>(
              entry, reader, reader_state, decoded),
          make_constkey_entry_handler<std::get<A>(aliases), ColdFallback>(
              entry, reader, reader_state, decoded)...};
    }(std::make_index_sequence<detail::FieldAliases<RawTry>::count>{});
  }

  template <bool DeferredKey = false, bool ColdFallback = false,
            std::size_t... I>
  static auto match_try_constkey_entry_tuple(auto& tuple, reader_type& reader,
                                             reader_state_type& reader_state,
                                             std::index_sequence<I...>) -> bool {
    const auto key_ctx =
        DecodeContext<void, reader_type, TryPhase::first>{reader, reader_state};

    auto scan_key = [&]() -> std::string_view {
      return (::hosq::scan::scalar | ::hosq::decode::string_view)
          .invoke(key_ctx);
    };

    bool decoded = false;
    auto make_all_handlers = [&]() {
      if constexpr (detail::tuple_has_aliases_v<decltype(tuple)>) {
        return std::tuple_cat(make_constkey_entry_handlers<ColdFallback>(
            std::get<I>(tuple), reader, reader_state, decoded)...);
      } else {
        return std::tuple{make_constkey_entry_handler<
            detail::try_base_t<
                std::remove_cvref_t<decltype(std::get<I>(tuple))>>::key_literal,
            ColdFallback>(std::get<I>(tuple), reader, reader_state, decoded)...};
      }
    };
    auto handlers = make_all_handlers();

    bool matched;
    if constexpr (requires {
                    reader.match_const_key(reader_state, handlers, scan_key,
                                           std::bool_constant<DeferredKey>{});
                  }) {
      matched = reader.match_const_key(reader_state, handlers, scan_key,
                                       std::bool_constant<DeferredKey>{});
    } else {
      matched = hosq::meta::match(scan_key(), handlers);
    }
    if (!matched) return false;

    return decoded;
  }

  template <size_t... I>
  static auto match_try_entry_tuple(auto& tuple, reader_type& reader,
                                    reader_state_type& reader_state,
                                    std::index_sequence<I...>) -> bool {
    return (
        ([&]() HOSQ_ALWAYS_INLINE_ATTR -> bool {
          auto& entry = std::get<I>(tuple);

          static constexpr TryPhase phase =
              I == 0 ? TryPhase::first : TryPhase::normal;
          using entry_type = std::remove_cvref_t<decltype(entry)>;

          using key_elem_type = entry_type::key_type;
          using key_elem_value_type = typename key_elem_type::storage_type;
          using key_elem_context_type =
              DecodeContext<key_elem_value_type, R, phase>;
          static constexpr bool key_is_const_decodable =
              key_elem_type::template decoder_const_invokable<
                  key_elem_context_type>;
          using key_elem_raw_result_type =
              decode_raw_result_t<key_is_const_decodable, key_elem_type,
                                  key_elem_context_type>;

          using value_elem_type = entry_type::value_type;
          using value_elem_value_type = typename value_elem_type::storage_type;
          using value_elem_context_type =
              DecodeContext<value_elem_value_type, R, TryPhase::first>;
          static constexpr bool value_is_const_decodable =
              value_elem_type::template decoder_const_invokable<
                  value_elem_context_type>;
          using value_elem_raw_result_type =
              decode_raw_result_t<value_is_const_decodable, value_elem_type,
                                  value_elem_context_type>;

          auto& key_elem = ::hosq::detail::EntryAccess::key_elem(entry);
          auto key_ctx = make_decode_context<key_elem_type, phase>(
              key_elem, reader, reader_state);
          if constexpr (key_is_const_decodable) {
            if constexpr (detail::MatchResultT<key_elem_raw_result_type>) {
              const auto& const_key_ctx = key_ctx;
              if (detail::invoke_decode(key_elem, const_key_ctx).status ==
                  DecodeStatus::no_match) {
                return false;
              }
            } else {
              (void)detail::invoke_decode(key_elem, key_ctx);
            }
            if (detail::reader_error(reader, reader_state)) return false;

            if constexpr (detail::MatchResultT<value_elem_raw_result_type>) {
              auto checkpoint = reader_state.checkpoint();
              const auto key_token = reader.current_token(reader_state);
              if (!hosq::next_token<ReadPosition::member_value>(
                      reader, reader_state)) [[unlikely]] {
                return false;
              }

              auto& value_elem = ::hosq::detail::EntryAccess::value_elem(entry);
              auto value_ctx =
                  make_decode_context<value_elem_type, TryPhase::first>(
                      value_elem, reader, reader_state);
              const auto outcome = detail::invoke_decode(value_elem, value_ctx);
              if (outcome.status == DecodeStatus::no_match) {
                rollback_try_candidate(reader, reader_state,
                                       std::move(checkpoint), key_token);
                return false;
              }
              return true;
            } else {
              if (!hosq::next_token<ReadPosition::member_value>(
                      reader, reader_state)) [[unlikely]] {
                return false;
              }
              auto& value_elem = ::hosq::detail::EntryAccess::value_elem(entry);
              auto value_ctx =
                  make_decode_context<value_elem_type, TryPhase::first>(
                      value_elem, reader, reader_state);
              (void)detail::invoke_decode(value_elem, value_ctx);
              return true;
            }

          } else {
            auto checkpoint = reader_state.checkpoint();
            const auto key_token = reader.current_token(reader_state);
            if constexpr (detail::MatchResultT<key_elem_raw_result_type>) {
              {
                const auto outcome = detail::invoke_decode(key_elem, key_ctx);
                if (outcome.status == DecodeStatus::no_match) {
                  rollback_try_candidate(reader, reader_state,
                                         std::move(checkpoint), key_token);
                  return false;
                }
              }
            } else {
              (void)detail::invoke_decode(key_elem, key_ctx);
            }
            if (detail::reader_error(reader, reader_state)) return false;

            if (!hosq::next_token<Expect::member_value>(reader, reader_state))
                [[unlikely]] {
              return false;
            }

            auto& value_elem = ::hosq::detail::EntryAccess::value_elem(entry);
            auto value_ctx =
                make_decode_context<value_elem_type, TryPhase::first>(
                    value_elem, reader, reader_state);
            {
              if constexpr (detail::MatchResultT<value_elem_raw_result_type>) {
                const auto outcome =
                    detail::invoke_decode(value_elem, value_ctx);
                if (outcome.status == DecodeStatus::no_match) {
                  rollback_try_candidate(reader, reader_state,
                                         std::move(checkpoint), key_token);
                  return false;
                }
              } else {
                (void)detail::invoke_decode(value_elem, value_ctx);
              }
            }
            return true;
          }
        }() || detail::reader_error(reader, reader_state).has_error()) ||
        ...);
  }

  template <bool DeferredKey, class ConstKeyTuple, class EntryTuple>
  [[nodiscard]]
  static HOSQ_COLD_NOINLINE auto decode_try_entries_fallback(
      ConstKeyTuple& const_key_entries, EntryTuple& entries, reader_type& reader,
      reader_state_type& reader_state) -> detail::ErrorState {
    constexpr auto const_key_tuple_size =
        std::tuple_size_v<std::remove_cvref_t<ConstKeyTuple>>;
    constexpr auto entry_tuple_size =
        std::tuple_size_v<std::remove_cvref_t<EntryTuple>>;
    bool matched = true;
    while (matched) [[likely]] {
      if (!hosq::next_token<Expect::next_member_or_end>(reader, reader_state))
          [[unlikely]] {
        return detail::reader_error(reader, reader_state);
      }

      const auto& tok = reader.current_token(reader_state);
      if (tok.type == TokenType::ObjectEnd) {
        return detail::ErrorState::ok();
      }

      matched = false;

      if constexpr (const_key_tuple_size > 0) {
        matched = match_try_constkey_entry_tuple<DeferredKey, true>(
            const_key_entries, reader, reader_state,
            std::make_index_sequence<const_key_tuple_size>{});
      }
      if (detail::reader_error(reader, reader_state))
        return detail::reader_error(reader, reader_state);

      if (!matched) {
        if constexpr (entry_tuple_size > 0) {
          matched = match_try_entry_tuple(
              entries, reader, reader_state,
              std::make_index_sequence<entry_tuple_size>{});
        }
      }
      if (detail::reader_error(reader, reader_state))
        return detail::reader_error(reader, reader_state);
    }

    return detail::fail_reader(
        reader, reader_state,
        detail::ErrorInfo{
            .code = ErrorCode::unknown_member,
            .offset = reader.current_token(reader_state).offset,
            .detail = "no try entry candidate matched object member",
        });
  }

  template <detail::AsTryEntryTupleT T>
    requires(!detail::AsNamedEntryTupleT<T>)
  [[nodiscard]]
  static HOSQ_ALWAYS_INLINE auto decode_impl(T& t, reader_type& reader,
                                             reader_state_type& reader_state)
      -> detail::ErrorState {
    if (detail::reader_error(reader, reader_state))
      return detail::reader_error(reader, reader_state);
    const auto& tok = reader.current_token(reader_state);
    if (tok.type != TokenType::ObjectBegin) [[unlikely]] {
      return detail::fail_reader(
          reader, reader_state,
          detail::ErrorInfo{
              .code = ErrorCode::type_mismatch,
              .offset = tok.offset,
              .detail = "expected object while decoding try entry tuple",
          });
    }

    auto tuple = detail::as_tuple(t);

    auto [const_key_entries, entries] =
        decompose_const_key_entry_tuple_and_entry_tuple(tuple);

    constexpr auto const_key_tuple_size =
        std::tuple_size_v<std::remove_cvref_t<decltype(const_key_entries)>>;

    constexpr auto entry_tuple_size =
        std::tuple_size_v<std::remove_cvref_t<decltype(entries)>>;

    // Only the standard skip pair has no observable work before resolving
    // its key. Custom key pipelines keep the original resolved-key contract.
    constexpr bool deferred_key = [] {
      if constexpr (entry_tuple_size == 1) {
        using Entry = std::remove_cvref_t<
            std::tuple_element_t<0, std::remove_cvref_t<decltype(entries)>>>;
        if constexpr (requires {
                        typename Entry::key_type::decoder_type;
                        typename Entry::value_type::decoder_type;
                      }) {
          return std::same_as<typename Entry::key_type::decoder_type,
                              std::remove_cvref_t<decltype(scan::scalar |
                                                           decode::skip)>> &&
                 std::same_as<typename Entry::value_type::decoder_type,
                              std::remove_cvref_t<decltype(decode::skip)>>;
        }
      }
      return false;
    }();
    // The reader can consume projected members while the standard skip pair
    // is active, or when all entries have constant keys. Resume normal
    // dispatch at the first unhandled member.
    constexpr bool has_projection =
        const_key_tuple_size > 0 && (deferred_key || entry_tuple_size == 0) &&
        !detail::tuple_has_aliases_v<decltype(const_key_entries)> && requires {
          ext::EntryInput<R>{}.template decode_projection_members<deferred_key>(
              const_key_entries, reader, reader_state);
        };
    if constexpr (has_projection) {
      if constexpr (std::same_as<
                        decltype(ext::EntryInput<R>{}
                                     .template decode_projection_members<
                                         deferred_key>(const_key_entries, reader,
                                                       reader_state)),
                        bool>) {
        if (ext::EntryInput<R>{}
                .template decode_projection_members<deferred_key>(
                    const_key_entries, reader, reader_state)) [[likely]]
          return detail::reader_error(reader, reader_state);
      } else {
        ext::EntryInput<R>{}.template decode_projection_members<deferred_key>(
            const_key_entries, reader, reader_state);
      }
      if (detail::reader_error(reader, reader_state))
        return detail::reader_error(reader, reader_state);
      return decode_try_entries_fallback<deferred_key>(
          const_key_entries, entries, reader, reader_state);
    } else {
      bool matched = true;
      while (matched) [[likely]] {
        if (!hosq::next_token<Expect::next_member_or_end>(reader, reader_state))
            [[unlikely]] {
          return detail::reader_error(reader, reader_state);
        }

        const auto& tok = reader.current_token(reader_state);
        if (tok.type == TokenType::ObjectEnd) {
          return detail::ErrorState::ok();
        }

        matched = false;

        if constexpr (const_key_tuple_size > 0) {
          matched = match_try_constkey_entry_tuple<deferred_key>(
              const_key_entries, reader, reader_state,
              std::make_index_sequence<const_key_tuple_size>{});
        }
        if (detail::reader_error(reader, reader_state))
          return detail::reader_error(reader, reader_state);

        if (!matched) {
          if constexpr (entry_tuple_size > 0) {
            matched = match_try_entry_tuple(
                entries, reader, reader_state,
                std::make_index_sequence<entry_tuple_size>{});
          }
        }
        if (detail::reader_error(reader, reader_state))
          return detail::reader_error(reader, reader_state);
      }

      return detail::fail_reader(
          reader, reader_state,
          detail::ErrorInfo{
              .code = ErrorCode::unknown_member,
              .offset = reader.current_token(reader_state).offset,
              .detail = "no try entry candidate matched object member",
          });
    }
  }

 private:
  reader_type reader_{};
  reader_state_type reader_state_{};
};

/// Free-function convenience wrapper.
template <ReaderConcept R, class T>
  requires detail::RequiredDecoderAcceptableT<T>
[[nodiscard]]
auto decode_into(T& t, typename R::input_type input, DecodeOptions options = {})
    -> Error {
  Decoder<R> decoder;
  return decoder.decode(t, input, options);
}

/// Strict document convenience wrapper. Unlike decode_into, also requires the
/// reader to reach End after decoding the root value.
template <ReaderConcept R, class T>
  requires detail::RequiredDecoderAcceptableT<T>
[[nodiscard]]
auto decode_document_into(T& t, typename R::input_type input,
                          DecodeOptions options = {}) -> Error {
  Decoder<R> decoder;
  return decoder.decode_document(t, input, options);
}

/// Concise alias for decode_document_into.
template <ReaderConcept R, class T>
  requires detail::RequiredDecoderAcceptableT<T>
[[nodiscard]]
auto parse(T& t, typename R::input_type input, DecodeOptions options = {})
    -> Error {
  return decode_document_into<R>(t, input, options);
}

/// Convenience overload for schema-parameterized readers (e.g.
/// hosq::parse<cli::Reader>(target, input) deduces cli::Reader<T>).
template <template <class...> class R, class T>
  requires detail::RequiredDecoderAcceptableT<T> && ReaderConcept<R<T>>
[[nodiscard]]
auto parse(T& t, typename R<T>::input_type input, DecodeOptions options = {})
    -> Error {
  return decode_document_into<R<T>>(t, input, options);
}

}  // namespace hosq
