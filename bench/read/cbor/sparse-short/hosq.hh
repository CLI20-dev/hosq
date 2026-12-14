#pragma once

#include <hosq.hh>

#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"

namespace hosq_bench::read_cbor::sparse_short {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader = HosqCodec<hosq::cbor::Reader<>, hosq::cbor::Writer<>, T>;

}  // namespace hosq_bench::read_cbor::sparse_short
