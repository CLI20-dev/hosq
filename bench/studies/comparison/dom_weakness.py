"""Compare full DOM reads from one or more json_dom/run.py CSV files."""

import argparse
import csv
import math
from statistics import median

VARIANTS = ("hosq_owned", "hosq_jit_owned", "yyjson", "simd_reuse_pad")


CASES = (
    "twitter", "compact", "geonames",
    "twitter-digits", "twitter-shuffle", "utf8-newlines", "utf8-plain",
    "record-flat32", "record-one32", "record-width8", "record-width9",
    "prefix-geonames", "mixed-geonames",
)


def read_run(path):
    cases = {}
    with open(path, newline="") as stream:
        for row in csv.DictReader(stream):
            case, variant = row["case"], row["variant"]
            if variant not in VARIANTS:
                continue
            if case not in CASES:
                continue
            blocks = cases.setdefault((case, int(row["bytes"])), {})
            key = (variant, int(row["block"]))
            time = float(row["us_per_doc"])
            if key in blocks or not math.isfinite(time) or time <= 0:
                raise ValueError(f"{path}: invalid sample for {case}/{key}")
            blocks[key] = time

    expected = {(name, block) for name in VARIANTS for block in range(15)}
    if len(cases) != len(CASES) or {c for c, size in cases} != set(CASES):
        raise ValueError(f"{path}: missing stress cases or inconsistent input size")
    if any(blocks.keys() != expected for blocks in cases.values()):
        raise ValueError(f"{path}: missing cases or incomplete blocks")
    return cases


def report(paths):
    runs = [read_run(path) for path in paths]
    if any(run.keys() != runs[0].keys() for run in runs[1:]):
        raise ValueError("case names or input sizes differ between runs")
    print("| Case | Bytes | HOSQ off | HOSQ on | yyjson | simd reused | JIT Δ | On faster |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|")
    for case, size in sorted(runs[0], key=lambda key: CASES.index(key[0])):
        samples = [run[case, size] for run in runs]
        times = [
            median(s[name, i] for s in samples for i in range(15)) for name in VARIANTS
        ]
        changes = [
            median(s["hosq_jit_owned", i] / s["hosq_owned", i] - 1 for i in range(15))
            for s in samples
        ]
        wins = sum(delta < 0 for delta in changes)
        columns = " | ".join(f"{t:.4f}" for t in times)
        print(f"| {case} | {size} | {columns} | {median(changes):+.2%} | {wins}/{len(runs)} |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", nargs="+")
    report(parser.parse_args().csv)
