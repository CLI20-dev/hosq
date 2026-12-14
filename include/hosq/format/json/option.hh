#pragma once

#include "hosq/format/detail/option.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq::json {

enum class Feature { jit, check_duplication, check_utf8 };
inline constexpr auto check_utf8 = Feature::check_utf8;
inline constexpr auto jit = Feature::jit;
inline constexpr auto check_duplication = Feature::check_duplication;

namespace detail {

using ::hosq::detail::option::Overrides;
using ::hosq::detail::option::resolve_options;

template <Feature Flag, bool On>
struct Toggle {
  template <class Options>
  static constexpr void apply(Options& out) {
    if constexpr (Flag == Feature::jit)
      out.jit = On;
    else if constexpr (Flag == Feature::check_utf8)
      out.check_utf8 = On;
    else if constexpr (Flag == Feature::check_duplication) {
      static_assert(
          requires { out.check_duplication; },
          "duplicate checks are a JSON reader option");
      out.check_duplication = On;
    }
  }
};

}  // namespace detail

// Clang-tidy 23 diagnoses enum template arguments as casts on instantiation.
// NOLINTBEGIN(modernize-avoid-c-style-cast)
template <Feature Flag>
inline constexpr auto enable = detail::Overrides<detail::Toggle<Flag, true>>{};

template <Feature Flag>
inline constexpr auto disable = detail::Overrides<detail::Toggle<Flag, false>>{};
// NOLINTEND(modernize-avoid-c-style-cast)

using ::hosq::detail::option::max_depth;

}  // namespace hosq::json
