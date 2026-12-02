#pragma once

#include "hosq/element.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/extended_decode.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/types_field.hh"

namespace hosq::types::value {
using Instant = detail::ScalarValue<decode::instant>;
using OffsetDateTime = detail::ScalarValue<decode::offset_date_time>;
using LocalDateTime = detail::ScalarValue<decode::local_date_time>;
using LocalDate = detail::ScalarValue<decode::local_date>;
using LocalTime = detail::ScalarValue<decode::local_time>;
using Decimal128 = detail::ScalarValue<decode::decimal128>;
using ObjectId = detail::ScalarValue<decode::object_id>;
using BsonTimestamp = detail::ScalarValue<decode::bson_timestamp>;
using Extension = detail::ScalarValue<decode::msgpack_extension>;
}  // namespace hosq::types::value

namespace hosq::types {
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using Instant = detail::ScalarField<K, decode::instant, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using OffsetDateTime = detail::ScalarField<K, decode::offset_date_time, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using LocalDateTime = detail::ScalarField<K, decode::local_date_time, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using LocalDate = detail::ScalarField<K, decode::local_date, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using LocalTime = detail::ScalarField<K, decode::local_time, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using Decimal128 = detail::ScalarField<K, decode::decimal128, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using ObjectId = detail::ScalarField<K, decode::object_id, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using BsonTimestamp = detail::ScalarField<K, decode::bson_timestamp, Options>;
template <StringLiteral K, FieldOptions Options = FieldOptions::none>
using Extension = detail::ScalarField<K, decode::msgpack_extension, Options>;
}  // namespace hosq::types
