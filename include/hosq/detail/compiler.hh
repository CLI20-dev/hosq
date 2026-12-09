#pragma once

#if defined(HOSQ_TEST_ONLY_FAST_PATH) && defined(HOSQ_TEST_ONLY_SLOW_PATH)
#error \
    "HOSQ_TEST_ONLY_FAST_PATH and HOSQ_TEST_ONLY_SLOW_PATH are mutually exclusive"
#endif

namespace hosq::detail {

#ifdef HOSQ_TEST_ONLY_SLOW_PATH
inline constexpr bool use_fast_paths = false;
#else
inline constexpr bool use_fast_paths = true;
#endif

#ifdef HOSQ_TEST_ONLY_FAST_PATH
inline constexpr bool require_fast_paths = true;
#else
inline constexpr bool require_fast_paths = false;
#endif

}  // namespace hosq::detail

// Function declarations and lambda attributes require different syntax.
#if defined(__GNUC__) || defined(__clang__)
#define HOSQ_ALWAYS_INLINE_ATTR __attribute__((always_inline))
#define HOSQ_ALWAYS_INLINE inline HOSQ_ALWAYS_INLINE_ATTR
#define HOSQ_COLD_NOINLINE __attribute__((cold, noinline))
#elif defined(_MSC_VER)
#define HOSQ_ALWAYS_INLINE_ATTR
#define HOSQ_ALWAYS_INLINE __forceinline
#define HOSQ_COLD_NOINLINE __declspec(noinline)
#else
#define HOSQ_ALWAYS_INLINE_ATTR
#define HOSQ_ALWAYS_INLINE inline
#define HOSQ_COLD_NOINLINE
#endif

#if defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
// Required in #if expressions that guard x86 intrinsics.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage, *-macro-to-enum)
#define HOSQ_X86_AVX2_AVAILABLE 1
#if defined(__AVX2__)
#define HOSQ_TARGET_AVX2
#else
#define HOSQ_TARGET_AVX2 __attribute__((target("avx2")))
#endif
namespace hosq::detail {

HOSQ_ALWAYS_INLINE auto cpu_supports_avx2() noexcept -> bool {
#if defined(__AVX2__)
  return true;
#else
  static const bool supported = __builtin_cpu_supports("avx2");
  return supported;
#endif
}

}  // namespace hosq::detail
#else
// Required in #if expressions that guard x86 intrinsics.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage, *-macro-to-enum)
#define HOSQ_X86_AVX2_AVAILABLE 0
#define HOSQ_TARGET_AVX2
#endif
