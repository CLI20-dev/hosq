# Shared decimal pair table

The decimal integer writer uses one 200-byte table of the ASCII pairs 00 through 99. The binary formats do not use it. The new block decomposition is used by JSON's compact record integer-array writer for magnitudes at least 10,000 (32/64-bit destinations) and YAML's native 32/64-bit integer-array writer. TOML retains its existing array decomposition and uses the same physical table. JSON floating-point code shares the table but keeps its conversion algorithm.

## Write-only benchmark

Build the same harness against the base and candidate headers, and pin Glaze v9.1.0 for both builds. Build with `-DHOSQ_REVIEW_INT64` for wide64, and without it for legacy/wide.

```sh
clang++ -std=c++23 -O3 -DNDEBUG -Iinclude -isystem "$GLAZE_INCLUDE" \
  bench/formats/glaze-review/write_only.cc -o write_only
python3 bench/formats/glaze-review/fixtures.py make /tmp/decimal-inputs \
  --profiles legacy wide wide64 --rows 1000 10000
./write_only json /tmp/decimal-inputs/wide64/10000/input.json hosq fresh 4 /tmp/output.json
```

The command prints output bytes and microseconds/document. The model is read and converted before timing. Both writers consume the same values and owned variable-length arrays. `fresh` constructs a new output per iteration; `reserved` clears and reuses a pre-reserved 8 MiB string. Switch the producer to `glaze` for its default writer. Take repeated rotated measurements, holding CPU/toolchain, input, width and lifecycle fixed. The per-process self-read sanity check is outside timing. Check HOSQ baseline/candidate byte equality; for Glaze validate semantics independently with `fixtures.py verify-writers`, since text spellings may differ. CBOR with and without typed tags are intentionally separate wire layouts. The TOML writer emits the same layout for both input styles, so AoT and inline inputs do not define distinct write benchmarks.

This benchmark is a record writer comparison, not a stand-alone integer-kernel result. It doesn't cover FlexBuffers against Glaze, which does not implement that format. Use the project's format conformance suite for FlexBuffers.
