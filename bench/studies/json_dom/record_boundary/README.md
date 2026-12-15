# Compact DOM record boundary

These tiny inputs exercise transitions between adjacent-record parsing and
the generic object driver. Keep them outside the seven P0 cases. Compare
time per document in paired blocks. Removing bytes changes the work.

Build `$W/compare` as in [the DOM benchmark](../README.md), then run from
the repository root with a fresh output directory.

```sh
python3 bench/studies/json_dom/record_boundary/generate.py "$W/records"
(
  cd "$W/records" || exit 1
  for case in full drop last flat6 one6 flat8 one8 flat32 one32 width8 width9
  do
    ../compare "$case.json" "$case" || exit 1
    for impl in hosq_owned simd_reuse_pad yyjson
    do
      cmp "$case.json" "$case.$impl.json" || exit 1
    done
  done
) > "$W/records.csv"
```

Use `hosq_owned` (JIT off), `simd_reuse_pad` and `yyjson`. Pair by case
and block. Tiny cases are sensitive to allocation and code layout.

## Derivation

Start with the pinned Twitter input in the parent README. Remove whitespace
outside strings without reserializing tokens. Pass that file with
`--compact FILE` to verify its SHA-256 and the extracted keys and digits.
Replace each scalar value by its zero-based ordinal modulo ten in document
order. Retain the first users from `statuses[].user`. Take the first
common scalar keys of at most 12 bytes in their original order.

* `full` has five rows of two keys. `drop` deletes only the second row's
  `id_str`. `last` moves this deletion to the final row. Both have nine
  members and 24 nodes including keys. Restoring the member regenerates
  `full`.
* `flatN` keeps only `id`. `oneN` changes its second occurrence to the
  synthetic `ix`. Exactly one byte changes. Values, positions and node
  counts match. Six rows are the local parse crossover. Use 32 to give
  more margin for timing and full traversal.
* `width8` and `width9` keep three rows. Adding `listed_count` adds six
  nodes, exceeds the fixed-record width and promotes three key tables.
  This pair alone cannot isolate either effect.

On Apple M3 with Nix Clang 23.1.5, simdjson 5.0.2 and yyjson 0.5.1, the
strict owned reader beat both on full, flat32 and width8 and trailed both
on drop, one32 and width9. These are observations, not test assertions.
