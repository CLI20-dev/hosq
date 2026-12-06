# Format benchmarks

The primary `mixed-types` input has booleans, strings, signed and unsigned
scalars, and separate variable-length integer and floating-point arrays.
The seven inputs are `mixed-types`, `sparse-short`, `long-mixed64`,
`escaped-text`, and three cases with 512 records and a 4 KiB string each:

- `long-ascii`: plain ASCII.
- `long-escaped`: the same text with a quote, backslash or newline every 77 bytes.
- `long-unicode`: repeated `観!`, with three of every four bytes non-ASCII.

Each case directory contains the fixture and library adapters. Open
`main.cc` for the timing loops and `input.hh` for the generated inputs.

```sh
bin=$(nix build .#bench-formats --no-link --print-out-paths)
python3 bench/formats/report-triplet.py "$bin/bin" /tmp/hosq-bench
```

`table.md` and `table.csv` report median CPU µs per document, with seven
interleaved repetitions. Read-fresh uses identical bytes and a fresh owned
destination. Writes start from typed values: building an intermediate DOM
is timed if the adapter needs one. Write-fresh creates its output each time. Validation
checks every field outside timing. Valid output bytes and library validation
policies may differ; these are timings of the benchmark adapters, not a
claim of equivalent error checking. Glaze 9.1 writes ordinary CBOR arrays
here and does not provide FlexBuffers.

The [Glaze-only audit](glaze-review/run.sh) can still generate larger
inputs with shuffled keys; its numbers are not the three-way report.
