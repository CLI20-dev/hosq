"""Run the standalone DOM reader comparison and verify every serialization."""

import argparse
import csv
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from statistics import geometric_mean, median

from irregular_tree import DEFAULT_SEEDS, tree
from weakness import cases

P0 = [
    "service-config",
    "station-window",
    "order-ledger",
    "translation-map",
    "route-network",
    "natural-earth",
    "geonames",
]
PROFILES = [
    "escaped-text",
    "long-ascii",
    "long-escaped",
    "long-mixed64",
    "long-unicode",
    "mixed-types",
    "sparse-short",
]
TWITTER_SHA = "30721e496a8d73cfc50658923c34eb2c0fbe15ee6835005e43ee624d8dedf200"
INPUTS = Path(os.environ.get("HOSQ_BENCH_READ_DIR", Path(__file__).resolve().parents[3] / "build/bench/read")) / "json"


def unique_object(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError("duplicate JSON key")
    return result


def equal(a, b):
    if isinstance(a, dict):
        return (
            isinstance(b, dict)
            and list(a) == list(b)
            and all(equal(v, b[k]) for k, v in a.items())
        )
    if isinstance(a, list):
        return isinstance(b, list) and len(a) == len(b) and all(map(equal, a, b))
    return a == b and isinstance(a, bool) == isinstance(b, bool)


def measure(binary, name, data, writer, group):
    expected = json.loads(data, object_pairs_hook=unique_object)
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        source = root / "input.json"
        source.write_bytes(data)
        output = subprocess.check_output([binary, source, name], cwd=root, text=True)
        rows = list(csv.reader(output.splitlines()))
        samples = {}
        for case, size, block, loops, label, us in rows:
            if case != name or int(size) != len(data):
                raise ValueError("wrong input")
            samples.setdefault(label, {})[int(block)] = float(us)
        expected_variants = {
            "hosq_owned", "hosq_borrow", "hosq_jit_owned", "hosq_reuse_owned",
            "hosq_reuse_borrow", "hosq_jit_reuse_owned", "simd_fresh_pad",
            "simd_reuse_pad", "simd_fresh_unpad", "simd_reuse_unpad", "yyjson",
            "simd_fresh_copy", "simd_reuse_copy",
        }
        if (len(rows) != 15 * len(expected_variants)
                or samples.keys() != expected_variants):
            raise ValueError("incomplete comparison")
        for label, blocks in samples.items():
            path = root / f"{name}.{label}.json"
            actual = json.loads(path.read_bytes(), object_pairs_hook=unique_object)
            if blocks.keys() != set(range(15)) or not equal(expected, actual):
                raise ValueError(f"failed verification for {name}/{label}")
        writer.writerows([group, *row] for row in rows)
        return {key: median(values.values()) for key, values in samples.items()}


def main(binary, twitter, weakness_only=False):
    data = twitter.read_bytes()
    if hashlib.sha256(data).hexdigest() != TWITTER_SHA:
        raise ValueError("wrong twitter.json SHA-256")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(
        ["group", "case", "bytes", "block", "loops", "variant", "us_per_doc"]
    )
    # Preserve all tokens, including the original escape and number spellings.
    compact = re.sub(
        rb'"(?:[^"\\]|\\.)*"|\s+',
        lambda m: m[0] if m[0].startswith(b'"') else b"",
        data,
    )
    geo = (INPUTS / "geonames/input.json").read_bytes()
    if weakness_only:
        for name, raw in (("twitter", data), ("compact", compact), ("geonames", geo)):
            print(name, measure(binary, name, raw, writer, "reference"), file=sys.stderr)
    else:
        standard_cases(binary, data, compact, writer)
    for name, raw in cases(compact, geo):
        print(name, measure(binary, name, raw, writer, "weakness"), file=sys.stderr)


def measure_trees(binary, writer):
    rows = [
        measure(binary, f"irregular-tree-{seed}", tree(seed), writer, "tree")
        for seed in range(DEFAULT_SEEDS)
    ]
    # Varying sizes, equal weight per input in every pairwise ratio.
    return {name: geometric_mean(row[name] for row in rows) for name in rows[0]}


def standard_cases(binary, data, compact, writer):
    times = {}
    for group, names in (
        ("standard", P0),
        ("twitter", ["twitter"]),
        ("profile", PROFILES),
    ):
        for name in names:
            raw = (
                data
                if group == "twitter"
                else (INPUTS / name / "input.json").read_bytes()
            )
            times[name] = measure(binary, name, raw, writer, group)
            print(name, times[name], file=sys.stderr)
    times["irregular-tree"] = measure_trees(binary, writer)
    print("irregular-tree", times["irregular-tree"], file=sys.stderr)
    ascii_control = re.sub(rb"[\x80-\xff]", b"x", compact)
    for name, raw in (("compact", compact), ("ascii", ascii_control)):
        print(name, measure(binary, name, raw, writer, "diagnostic"), file=sys.stderr)
    standard = P0 + PROFILES
    for names in (P0, ["twitter"], standard, standard + ["irregular-tree"]):
        for variant in sorted(times["twitter"]):
            ratio = geometric_mean(
                times[n]["yyjson"] / times[n][variant] for n in names
            )
            print(len(names), variant, ratio, file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("twitter", type=Path)
    parser.add_argument("--weakness-only", action="store_true",
                        help="only Twitter, compact, GeoNames and the stress cases")
    args = parser.parse_args()
    main(args.binary.resolve(), args.twitter, args.weakness_only)
