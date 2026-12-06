#pragma once

#include "hosq/detail/record_encode.hh"
#include "hosq/detail/semantic_writer.hh"

namespace hosq::detail::semantic_record {

template <class S>
concept RecordStep = std::same_as<S, encode::detail::ValueImpl> || requires {
  typename S::element_type;
  requires std::same_as<
      S, encode::detail::TypedArrayImpl<typename S::element_type>>;
};

template <class S, class W, class Row>
consteval auto default_record_element() -> bool {
  if constexpr (std::same_as<S, encode::detail::ValueImpl>)
    return true;
  else {
    using E = typename S::element_type;
    return std::same_as<Row, typename E::storage_type> &&
           std::same_as<typename E::encoder_type,
                        record_encode::ValuePipeline> &&
           record_encode::IdentityInput<Row> &&
           record_encode::DefaultPipeline<W, record_encode::ValuePipeline>;
  }
}

// Native record batches are allowed only for the default semantic adapter.
template <class W, auto Step>
struct EncodeStep : SemanticEncodeStep<W, Step> {
  using ::hosq::detail::SemanticEncodeStep<W, Step>::encode;

  template <class Row>
    requires(record_encode::is_record<W, Row, true>()) &&
            (default_record_element<std::remove_cvref_t<decltype(Step)>, W,
                                    Row>()) &&
            std::same_as<typename WriterTraits<W>::native_record_traits,
                         WriterTraits<W>> &&
            std::same_as<typename ext::EncodeValue<W>::native_adapter,
                         ext::EncodeValue<W>> &&
            std::same_as<typename ext::EncodeValue<W>::native_encoder,
                         ext::EncodeValue<W>>
  static void encode(const std::vector<Row>& rows, W& writer) {
    const auto values = std::span<const Row>(rows);
    if constexpr (requires { writer.reserve_record_output(values); }) {
      writer.reserve_record_output(values);
      // Reserving alone must not replace the format's ordinary encoding.
      SemanticEncodeStep<W, Step>::encode(rows, writer);
    } else {
      // Take the snapshot before array punctuation can change the source,
      // even on standard libraries without the bounded batch writer.
      if (writer.contains_record_output(values))
        (void)::hosq::detail::encode_native_value(std::vector<Row>(rows),
                                                  writer);
      else if constexpr (requires { writer.write_records(values); })
        writer.write_records(values);
      else
        SemanticEncodeStep<W, Step>::encode(rows, writer);
    }
  }
};

}  // namespace hosq::detail::semantic_record
