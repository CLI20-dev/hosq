# DOM lookup and aggregation

Run `make && ./main` here. Use `./main --benchmark_filter=lookup` for
JSON Pointer lookups on an already parsed document.

The DOM benchmark uses the same compact input as the fixed-order projections.
Before timing it checks the value at every `/<row>/payload/count` pointer and
a missing pointer. It also checks every typed count and the final batch sum
against yyjson. To measure application work, run:

```sh
./main --benchmark_filter='^(process/sum_32|input_to_sum_32)/' \
  --benchmark_repetitions=5 --benchmark_min_time=0.10s
```

- `process/sum_32` takes a prebuilt DOM and the same 32 dispersed JSON Pointer
  strings, checks and reads each `payload.count` as a `uint64_t`, and sums the
  values modulo 2^64. DOM construction and destruction are outside the timer.
- `input_to_sum_32` starts from the input bytes and times through delivery of
  the same sum. The timer is paused during destruction after each iteration.

Both cases also include `yyjson_row_index`, an application-level variant that
builds a vector of root-array element pointers in one pass. It parses the row
ordinal from each query, indexes the vector and resolves the remaining pointer
with yyjson. It caches no field values. Index construction is timed in
`input_to_sum_32` and occurs during setup in `process/sum_32`.

Other cases isolate the costs of DOM construction and pointer resolution:

- `build` constructs and destroys a fresh DOM on every iteration.
- `lookup/first` and `lookup/last` test pointer existence on an already built
  DOM, repeatedly querying row 0 or row 2047 with the same pointer string.
- `lookup/dispersed_32` resolves all 32 dispersed pointers on a prebuilt DOM.
- `build_and_lookup_32` includes construction, 32 fixed-seed queries spread
  across the array, and destruction.

Input generation and pointer-string construction are outside the timed loops.
The HOSQ case constructs a fresh `Document<>`, copies the bytes with
`assign` and parses the full DOM. The default JSON reader preserves duplicate
members. yyjson uses its default allocator and read flags 0.
