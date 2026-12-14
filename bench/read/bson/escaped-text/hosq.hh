#pragma once

#include <hosq.hh>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"

namespace hosq_bench::read_bson::escaped_text {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader = HosqCodec<hosq::bson::Reader<>, hosq::bson::Writer<>, T>;

}  // namespace hosq_bench::read_bson::escaped_text
