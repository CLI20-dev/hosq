# fast_float provenance

The `.h` files in this directory are based on fast_float v8.2.10.

- Upstream: https://github.com/fastfloat/fast_float
- Source archive: https://codeload.github.com/fastfloat/fast_float/tar.gz/refs/tags/v8.2.10
- Archive SHA-256: `76f958dd97b1cf4d8862d1f0986a47d4bdfa8845252bae15ef0f40de3b95961f`
- Version: `v8.2.10`

The upstream `LICENSE-APACHE`, `LICENSE-BOOST`, and `LICENSE-MIT` files are
included beside the headers.

HOSQ local changes on AArch64 Clang and x86-64 GCC/Clang:

- `ascii_number.h` uses SWAR to consume partial decimal blocks when eight
  bytes are accessible. The scanner reports a known delimiter so callers
  can skip the scalar tail. On x86-64 targets compiled with SSSE3, adjacent
  multiply-adds convert eight digits at runtime. Constant evaluation and
  baseline x86-64 builds retain the scalar conversion.
- `parse_number.h` inlines `from_chars_int_advanced` to keep the default
  decimal base visible to the optimizer.
