#pragma once

#include <gtest/gtest.h>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"

namespace hosq::test {

using RuntimeReaderTypes =
    ::testing::Types<json::SimpleReader, json::FastReader<>>;

template <class Reader>
class RuntimeReaderTest : public ::testing::Test {};

}  // namespace hosq::test
