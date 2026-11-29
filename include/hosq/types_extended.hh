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
template <StringLiteral K>
using Instant = detail::ScalarField<K, decode::instant>;
template <StringLiteral K>
using OffsetDateTime = detail::ScalarField<K, decode::offset_date_time>;
template <StringLiteral K>
using LocalDateTime = detail::ScalarField<K, decode::local_date_time>;
template <StringLiteral K>
using LocalDate = detail::ScalarField<K, decode::local_date>;
template <StringLiteral K>
using LocalTime = detail::ScalarField<K, decode::local_time>;
template <StringLiteral K>
using Decimal128 = detail::ScalarField<K, decode::decimal128>;
template <StringLiteral K>
using ObjectId = detail::ScalarField<K, decode::object_id>;
template <StringLiteral K>
using BsonTimestamp = detail::ScalarField<K, decode::bson_timestamp>;
template <StringLiteral K>
using Extension = detail::ScalarField<K, decode::msgpack_extension>;
}  // namespace hosq::types
