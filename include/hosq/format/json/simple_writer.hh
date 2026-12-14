#pragma once

#include <cstddef>
#include <string>

#include "hosq/format/json/detail/token_writer.hh"
#include "hosq/writer_base.hh"

namespace hosq::json {

/// Not thread-safe. Use a separate writer and output buffer per thread.
template <std::size_t MaxDepth = 1024>
class SimpleWriter : public detail::TokenWriter<MaxDepth> {
  using Base = detail::TokenWriter<MaxDepth>;

 public:
  explicit SimpleWriter(std::string& output) noexcept : Base(output) {}
};

static_assert(WriterConcept<SimpleWriter<>>);

}  // namespace hosq::json

namespace hosq::detail {

template <std::size_t MaxDepth>
struct WriterErrorAccess<json::SimpleWriter<MaxDepth>>
    : WriterErrorAccess<json::detail::TokenWriter<MaxDepth>> {};

}  // namespace hosq::detail

namespace hosq {

template <std::size_t MaxDepth>
struct WriterTraits<json::SimpleWriter<MaxDepth>> {
  static constexpr Format format = Format::json;
  static constexpr bool is_binary_format = false;
};

}  // namespace hosq
