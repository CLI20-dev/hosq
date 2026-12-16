# Benchmark studies

| What to measure | Study |
|---|---|
| DOM lookup and aggregation | [DOM](../dom/) |
| Read one, five or all fields and compare JSON writes | [JSON comparisons](comparison/README.md) |
| Original, ordered and shuffled keys across seven formats | [Key order](../support/README.md#key-order) |
| Twitter, irregular trees, JIT and parser reuse | [JSON DOM](json_dom/README.md) |
| Fresh and reused documents across seven formats | [Document](document/README.md) |
| Compile time and compiler memory use | [Schema compilation](compile_time/README.md) |
| Performance changes between revisions | [Local comparisons](performance/README.md) |

Run commands from the repository root. See [inputs](../support/README.md)
for the seven documents and seven controlled profiles.

## JSON DOM benchmark priorities

Use these priorities to guide performance investigations. They reflect how
closely the inputs represent complete documents. Production traffic may
justify a different order.

| Priority | Inputs | What to check |
|---|---|---|
| P0 | Five primary documents, Natural Earth and GeoNames | Compare fresh DOM reads and writes separately. Inspect regressions in each document, including small inputs. |
| P1 | Seven controlled profiles, compact variants of primary documents | Isolate costs such as UTF-8 validation, escaping, number parsing and whitespace handling. |
| P2 | Synthetic JIT experiments such as 8,000 rows with rotating keys, constant columns or uniform code arrays | Test a specific optimization and its fallback. Raise the priority when a representative workload shows the same pattern. |

For a JSON DOM comparison with yyjson, show the seven P0 documents first.
Also report the complete 14 standard cases and the JSON DOM read mean
with [irregular-tree](json_dom/README.md#matrix-comparison) as case 15. Keep derived variants and
synthetic experiments separate to avoid counting a document multiple times.
For the tree, use the geometric mean of the seven seed-specific ratios.
Divide median yyjson time by median HOSQ time, so a ratio above
one favors HOSQ. Use the unweighted geometric mean of these ratios within
each group and identify whether the JIT was enabled.

## JSON diagnostics

### JSON number diagnostics

The [number benchmarks](../json/diagnostics/) measure decimal conversion alone
and parsing a complete numeric array. They run separately from the 14 cases.

```sh
./bench/setup.sh number_parse number_array
./build/bench/number_parse
./build/bench/number_array
```

### JSON write buffer placement

Keep the standard suite’s fresh-output timings as the API comparison. To check how much
the allocator's choice of address affects the result, build the optional
`json_write_layout` target in the configured benchmark build directory.

```sh
./bench/setup.sh json_write_layout
build/bench/json_write_layout > layout.csv
```

The diagnostic prepares ordinary owning DOMs for `long-unicode` and
`long-ascii`. HOSQ appends to a reserved string and yyjson uses a pool in
the same storage. Both start writing at the same byte for each offset from
a 16 KiB boundary. The input arenas and node layouts remain library-specific.
The runner checks each output against that writer's fresh output outside
timing. Each of four rounds reverses the previous traversal and writer order.

Compare the median CPU time per write across all 32 samples per document
and writer. Also inspect the median at each of the eight offsets to spot
placement sensitivity. Keep these results separate from fresh writes.

### Short stop codes

For a diagnostic of string arrays, concatenate each route's `stops` array
from [route-network](../support/workloads/fixtures.py) in input order.
Keep duplicates. The 24 routes contain 204 references to 96 stops, starting
with `["S000","S003","S006","S007","S010","S013","S016"]`. Two-space
indentation and a trailing newline give 2,043 input bytes. A compact write
from a prepared DOM produces 1,429 bytes. Time a fresh output buffer and
its destruction. Also measure the full document because the original
arrays contain only 3 to 14 codes each.
