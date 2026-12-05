# Format benchmarks

The primary `mixed-types` input has booleans, strings, signed and unsigned
scalars, and separate variable-length integer and floating-point arrays.
Diagnostic inputs isolate sparse short arrays, long mixed-width arrays,
escape-heavy UTF-8, and long unescaped strings. The generated `long-ascii`
case keeps the mixed schema and gives each of its 512 records a 4 KiB ASCII
string. Each format directory keeps the fixed input and library adapters
together. Open the case’s `main.cc` for the timing
loops and its `input.hh` for the values and diagnostic inputs.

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
