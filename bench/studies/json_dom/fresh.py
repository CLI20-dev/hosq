"""Pair JSON DOM parsers on the matrix bytes and the seeded tree and original Twitter inputs."""

import argparse
import csv
import hashlib
import json
import math
import os
import subprocess
import tempfile
from pathlib import Path

from irregular_tree import DEFAULT_SEEDS, tree
from run import P0, PROFILES, TWITTER_SHA, equal, unique_object

READERS = ("hosq", "yyjson", "simdjson", "simdjson-copy")


def measure(args, root):
    env = os.environ.copy()
    env.pop("HOSQ_COMPARE_REUSE", None)
    readers = READERS
    if args.reuse:
        readers = ("hosq-reuse", "simdjson-reuse", "simdjson-prepared")
        env["HOSQ_COMPARE_REUSE"] = "1"
    twitter = args.twitter.read_bytes()
    if hashlib.sha256(twitter).hexdigest() != TWITTER_SHA:
        raise ValueError("unexpected twitter.json")
    (root / "twitter.json").write_bytes(twitter)
    groups = dict.fromkeys(P0, "document") | dict.fromkeys(PROFILES, "profile")
    groups.update({"twitter": "fixed", "irregular-tree": "tree"})
    spec = "".join(f"{g} {case}\n" for case, g in groups.items())
    samples = {}
    for seed in range(args.seeds):
        for path in root.glob("*-*.json"):
            path.unlink()
        generated = tree(seed)
        (root / "irregular-tree.json").write_bytes(generated)
        subprocess.run([args.binary.resolve(), "--benchmark_out=run.json",
                        "--benchmark_out_format=json", "--benchmark_enable_random_interleaving=true",
                        f"--benchmark_repetitions={args.repetitions}",
                        f"--benchmark_min_time={args.min_time}"], cwd=root, input=spec,
                       text=True, check=True, stdout=subprocess.DEVNULL,
                       env={**env, "HOSQ_BENCH_SEED": str(seed)})
        report = json.loads((root / "run.json").read_bytes())
        ctx = report["context"]
        if (ctx["simdjson"], ctx["yyjson"]) != ("5.0.2", "0.12.0"):
            raise ValueError("unexpected parser version")
        names = {}
        for case in groups:
            data = (root / f"{case}-input.json").read_bytes()
            if case == "irregular-tree" and data != generated:
                raise ValueError(f"tree input mismatch for seed={seed}")
            expected = json.loads(data, object_pairs_hook=unique_object)
            for reader in readers:
                name = case + "-" + reader
                actual = json.loads((root / (name + ".json")).read_bytes(),
                                    object_pairs_hook=unique_object)
                if not equal(expected, actual):
                    raise ValueError(f"DOM mismatch in {name}, seed={seed}")
                names[name] = (case, reader, hashlib.sha256(data).hexdigest())
        for row in report["benchmarks"]:
            if row.get("error_occurred"):
                raise ValueError(row)
            if row["run_type"] != "iteration":
                continue
            case, reader, digest = names[row["run_name"]]
            key = (case, seed, row["repetition_index"], reader)
            if key in samples or row["time_unit"] != "us" or not (0 < row["cpu_time"] < math.inf):
                raise ValueError(row)
            samples[key] = (*key, ctx["bytes-" + case], ctx["wire-" + case], digest,
                            ctx["implementation"], row["iterations"], row["cpu_time"])
    if samples.keys() != {(c, s, r, lib) for c in groups for s in range(args.seeds)
                          for r in range(args.repetitions) for lib in readers}:
        raise ValueError("missing measurements")
    with args.output.open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(["case", "seed", "repetition", "library", "input_bytes",
                         "wire_fingerprint", "sha256", "simd_backend", "iterations", "cpu_us"])
        writer.writerows(samples.values())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("twitter", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--reuse", action="store_true")
    parser.add_argument("--seeds", type=int, default=DEFAULT_SEEDS)
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--min-time", default="0.005s")
    args = parser.parse_args()
    if min(args.seeds, args.repetitions) < 1:
        parser.error("seeds and repetitions must be positive")
    with tempfile.TemporaryDirectory() as tmp:
        measure(args, Path(tmp))
