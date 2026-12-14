#pragma once

#include <hosq.hh>

#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"

namespace hosq_bench::read_toml::long_mixed64 {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader = HosqCodec<hosq::toml::Reader<>, hosq::toml::Writer<>, T>;

}  // namespace hosq_bench::read_toml::long_mixed64
