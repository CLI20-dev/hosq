#pragma once

#include <hosq.hh>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"

namespace hosq_bench::read_json::sparse_short {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader = HosqCodec<hosq::json::Reader<>, hosq::json::Writer<>, T>;

}  // namespace hosq_bench::read_json::sparse_short
