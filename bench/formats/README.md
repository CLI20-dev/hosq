# Format benchmarks

`<format>/typed-record-array/` holds the exact input, one `bench_*.hh`
per library, and `main.cc` for verification and timing. The case decodes
and encodes a 512-record document with owned strings and integer arrays.

```sh
nix run .#bench-formats -- --list
nix run .#bench-formats -- --benchmark_min_time=1x
nix run .#bench-formats -- bson toml -- --benchmark_repetitions=5
```

To include Glaze 9.1.0, configure CMake with
`-DHOSQ_BENCH_GLAZE_INCLUDE=/path/to/glaze-9.1.0/include`.

For additional inputs (mixed widths, shuffled keys and Unicode), the
[Glaze harness](glaze-review/run.sh) uses [generated fixtures](glaze-review/fixtures.py)
and [side-by-side adapters](glaze-review/formats/). It includes
`sparse-short` (mostly empty, up to four small integers) and
`long-mixed64` (short rows interleaved with 128–384 mixed-width integers).

```sh
python3 -m pip install -r bench/formats/glaze-review/requirements.txt
GLAZE_INCLUDE=/path/to/glaze-9.1.0/include \
  bash bench/formats/glaze-review/run.sh /tmp/hosq-glaze
```

Compare matching buffer modes. Reads share wire bytes; writes share typed
values but can produce different bytes. CBOR packed and ordinary arrays are
different representations. FlexBuffers has no Glaze comparator.
