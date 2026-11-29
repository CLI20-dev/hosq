#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/reader_base.hh"

namespace hosq::ext {
/// Called on a resolved record key. Consume exactly its value, leaving the last
/// token current. A null output validates without retaining the value.
template <class Reader>
struct ReadMemberValue;
}  // namespace hosq::ext

namespace hosq {
/// An owned, validated wire value. Copies share immutable storage.
class CapturedValue {
 public:
  CapturedValue() = default;
  auto format() const noexcept -> Format {
    return data_ ? data_->format : Format::unknown;
  }
  auto bytes() const noexcept -> std::string_view {
    return data_ ? std::string_view(data_->bytes) : std::string_view{};
  }
  auto depth() const noexcept -> std::size_t { return data_ ? data_->depth : 0; }
  auto marker() const noexcept -> std::uint8_t {
    return data_ ? data_->marker : 0;
  }

 private:
  template <class Reader>
  friend struct ext::ReadMemberValue;
  struct Data {
    Format format;
    std::string bytes;
    std::size_t depth;
    std::uint8_t marker;
  };
  CapturedValue(Format format, std::string bytes, std::size_t depth = 0,
                std::uint8_t marker = 0)
      : data_(std::make_shared<const Data>(
            Data{format, std::move(bytes), depth, marker})) {}
  std::shared_ptr<const Data> data_;
};
}  // namespace hosq
