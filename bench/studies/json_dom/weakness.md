# Full DOM stress cases

The [three-library runner](README.md) includes ten additional inputs under
`weakness`. These rows never enter the standard 7, full 14 or original
Twitter score. They use the same 13 parser configurations and the same
untimed full-document verification as the original benchmark. The timer
covers DOM construction and destruction. It excludes access to deferred
string contents.

After building the comparator and setting `W` and `D` as in the parent
README, run from the repository root with Python 3.10 or later.

```sh
for i in 1 2 3 4 5 6; do
  python3 bench/studies/json_dom/run.py "$W/compare" "$D/twitter.json" --weakness-only \
    > "$W/weak-$i.csv" || exit 1
done
python3 bench/studies/comparison/dom_weakness.py "$W"/weak-*.csv
```

The short command includes original Twitter, compact Twitter and GeoNames
as references. The report also accepts complete runs produced without
`--weakness-only`. Supply one file per run of the same build and fixtures.
Times are medians of block averages in µs/document. Within a run, JIT Δ is
the median of the paired ratios `on / off - 1` over 15 blocks. The report
shows its median across runs and the count of runs with a negative change.
A small difference between the time columns can have the opposite sign
from the paired estimate. The shuffle seed is the same across launches.
JIT permission alone does not establish that generated code ran.

## What each pair probes

- `twitter-digits` replaces all 11,600 scalar values, in order, by their
  zero-based index modulo ten. Keys, order and container shapes survive.
  Value kinds and lengths change. Compare to compact per document.
- `twitter-shuffle` permutes scalar tokens **only within each byte length**
  using seed 8921. This keeps all key bytes, punctuation offsets and the
  scalar multiset. Value kinds may move between fields. It probes the
  effect of value order on the generic path.
- `utf8-newlines` wraps the original `statuses[65].text` token in an array.
  `utf8-plain` replaces eight escaped newlines by eight pairs of ASCII
  `x` bytes. Both are 338 bytes. Decoded lengths and values differ.
- `record-flat32` and `record-one32` differ by one byte in the second
  record's key. They share all scalar values and positions.
  `record-width8` and `record-width9` cross the small-key table and
  fixed-record limits. Adding a field adds six nodes across three rows.
  See [record derivation](record_boundary/README.md) for the exact keys.
- `prefix-geonames` wraps one 32-field object and the complete GeoNames
  document in an array. `mixed-geonames` places four compact Twitter
  documents before GeoNames in an array. Both expose routing decisions
  that overfit early wide objects and lose the fast path on later narrow
  records. Compare implementations on the same file. The combined document
  does more work than either reference alone.

The generator preserves wire spellings when moving tokens. Each variant
must parse the complete generated document. Timing changes are observations,
not correctness thresholds. A full pass over decoded keys and values needs
a separate traversal benchmark.

## Local check on Apple M3

Local dev bb92ffc with working changes, Nix Clang 23.1.5, simdjson 5.0.2
and yyjson 0.5.1. These are six launches per case (one full run and five
short runs), 15 shuffled blocks each. Experimental reader patches were
absent. Times are µs/document.

| Case | Bytes | HOSQ off | HOSQ on | yyjson | simd reused | JIT Δ | On faster |
|---|---:|---:|---:|---:|---:|---:|---:|
| twitter | 631515 | 205.4890 | 205.8728 | 154.8629 | 155.3377 | +0.48% | 2/6 |
| compact | 466906 | 176.0290 | 177.5012 | 127.6703 | 141.6740 | +0.83% | 1/6 |
| geonames | 2010164 | 709.6415 | 693.4227 | 891.8689 | 1023.8819 | -2.56% | 6/6 |
| twitter-digits | 235809 | 123.1627 | 124.5400 | 95.3426 | 108.4552 | +1.54% | 0/6 |
| twitter-shuffle | 466906 | 181.4861 | 182.3603 | 130.1728 | 142.0086 | +0.94% | 1/6 |
| utf8-newlines | 338 | 0.1255 | 0.1251 | 0.1547 | 0.1228 | +0.08% | 3/6 |
| utf8-plain | 338 | 0.0802 | 0.0795 | 0.1389 | 0.0912 | -1.49% | 6/6 |
| record-flat32 | 289 | 0.2156 | 0.2155 | 0.3462 | 0.3625 | +0.02% | 3/6 |
| record-one32 | 289 | 0.4222 | 0.4262 | 0.3506 | 0.3596 | +0.35% | 3/6 |
| record-width8 | 289 | 0.1614 | 0.1609 | 0.2200 | 0.2054 | -0.45% | 5/6 |
| record-width9 | 340 | 0.3063 | 0.3062 | 0.1996 | 0.2337 | -0.08% | 3/6 |
| prefix-geonames | 2010500 | 715.5304 | 696.1919 | 893.8116 | 1024.3160 | -2.37% | 6/6 |
| mixed-geonames | 3877794 | 1424.5174 | 1411.7188 | 1419.4019 | 1682.1363 | -1.10% | 6/6 |

In a separate instrumented run on the same reader, neither Twitter input
entered adaptive key JIT training. Of 152 record probes per input, five
on compact and zero on the original reached the adjacency check's success
branch. None passed the subsequent cost estimate. The small on/off
differences therefore do not measure a compiled key matcher. The one-byte
key edit almost doubled the off time on the 32-row pair, while the
unchanged GeoNames records consistently benefited from enabling JIT.
