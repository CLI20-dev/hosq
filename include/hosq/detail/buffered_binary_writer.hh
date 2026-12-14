#pragma once

#include <array>
#include <cstddef>
#include <cstring>
#include <exception>
#include <limits>
#include <string>
#include <string_view>

#include "hosq/detail/semantic_writer.hh"

namespace hosq::detail {

template <class Derived, std::size_t MaxOutput, bool StageFullBuffer = false>
class BufferedBinaryWriter : public SemanticWriter<Derived, MaxOutput> {
 public:
  BufferedBinaryWriter(const BufferedBinaryWriter&) = delete;
  BufferedBinaryWriter(BufferedBinaryWriter&&) = delete;
  auto operator=(const BufferedBinaryWriter&) -> BufferedBinaryWriter& = delete;
  auto operator=(BufferedBinaryWriter&&) -> BufferedBinaryWriter& = delete;

 private:
  friend Derived;

  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
  explicit BufferedBinaryWriter(std::string& output)
      : SemanticWriter<Derived, MaxOutput>(output) {}

  ~BufferedBinaryWriter() noexcept {
    if (buf_len_ == 0) return;
    // Complete documents are already flushed. Publish an unfinished prefix
    // on destruction, preserving an active exception if the output cannot grow.
#if defined(__cpp_exceptions)
    try {
      flush();
    } catch (...) {
      if (std::uncaught_exceptions() == 0) std::terminate();
    }
#else
    flush();
#endif
  }

  [[nodiscard]] HOSQ_ALWAYS_INLINE auto logical_size() const noexcept
      -> std::size_t {
    return this->output_.size() + buf_len_;
  }

  HOSQ_COLD_NOINLINE void flush() {
    if (buf_len_ != 0) {
      this->output_.append(buf_.data(), buf_len_);
      buf_len_ = 0;
    }
  }

  HOSQ_COLD_NOINLINE auto fail_flushed(ErrorCode code, std::string_view why)
      -> bool {
    flush();
    return this->fail(code, why);
  }

  HOSQ_ALWAYS_INLINE auto has_room(std::size_t count) -> bool {
    const auto cur = logical_size();
    const auto limit = MaxOutput < this->output_.max_size()
                           ? MaxOutput
                           : this->output_.max_size();
    if (cur > limit || count > limit - cur) [[unlikely]]
      return fail_flushed(ErrorCode::output_too_large, "writer output limit");
    return true;
  }

  HOSQ_COLD_NOINLINE auto put_bytes_slow(const char* data, std::size_t n)
      -> bool {
    if (!has_room(n)) return false;
    flush();
    // BSON keeps an exact-fit block staged. CBOR and MessagePack send an
    // exactly full block straight to the output.
    if (n < buf_.size() || (StageFullBuffer && n == buf_.size())) {
      std::memcpy(buf_.data(), data, n);
      buf_len_ = n;
    } else {
      this->output_.append(data, n);
    }
    return true;
  }

  HOSQ_ALWAYS_INLINE auto put_byte(unsigned value) -> bool {
    if constexpr (StageFullBuffer ||
                  MaxOutput != std::numeric_limits<std::size_t>::max()) {
      if (!has_room(1)) [[unlikely]]
        return false;
    }
    if (buf_len_ < buf_.size()) [[likely]] {
      buf_[buf_len_++] = static_cast<char>(value);
      return true;
    }
    const char c = static_cast<char>(value);
    return put_bytes_slow(&c, 1);
  }

  HOSQ_ALWAYS_INLINE auto put_bytes(const char* data, std::size_t n) -> bool {
    if constexpr (StageFullBuffer ||
                  MaxOutput != std::numeric_limits<std::size_t>::max()) {
      if (!has_room(n)) [[unlikely]]
        return false;
    }
    if (buf_len_ + n <= buf_.size()) [[likely]] {
      if (n != 0) std::memcpy(buf_.data() + buf_len_, data, n);
      buf_len_ += n;
      return true;
    }
    return put_bytes_slow(data, n);
  }

  // Only the prefix tracked by buf_len_ is ever read.
  std::array<char, 4096> buf_;
  std::size_t buf_len_ = 0;
};

}  // namespace hosq::detail
