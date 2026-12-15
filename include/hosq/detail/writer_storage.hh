#pragma once

#include <concepts>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/detail/type_traits.hh"

namespace hosq::detail {

// Contiguous storage understood by the direct document writers.
template <class T>
inline constexpr bool is_writer_sequence_v = is_specialization_v<T, std::vector>;

template <class T>
inline constexpr bool is_writer_sequence_v<std::span<const T>> = true;

template <class T>
concept WriterText =
    std::same_as<T, std::string> || std::same_as<T, std::string_view>;

}  // namespace hosq::detail
