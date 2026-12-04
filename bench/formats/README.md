# Format benchmarks

The primary `mixed-types` input has booleans, strings, signed and unsigned
scalars, and separate variable-length integer and floating-point arrays.
Three diagnostic inputs isolate sparse short arrays, long mixed-width arrays,
and escape-heavy UTF-8 text. Each format directory keeps the fixed input
and the library adapters together; diagnostic wires are generated in memory.

```sh
bin=$(nix build .#bench-formats --no-link --print-out-paths)
python3 bench/formats/report-triplet.py "$bin/bin" /tmp/hosq-bench
```

`table.md` and `table.csv` report median CPU µs per document, with seven
interleaved repetitions. Read-fresh uses identical bytes and a fresh owned
destination. Writes start from typed values: building an intermediate DOM
is timed if the adapter needs one. Write-fresh creates its output each time;
write-reserved reuses
the same initial capacity where the library exposes a reserve API. Validation
checks every field outside timing. Valid output bytes and library validation
policies may differ; these are timings of the benchmark adapters, not a
claim of equivalent error checking. Glaze 9.1 writes ordinary CBOR arrays
here and does not provide FlexBuffers.

The [Glaze-only audit](glaze-review/run.sh) can still generate larger
inputs with shuffled keys; its numbers are not the three-way report.
