"""Pair full Document reads from two executables built from read.cc."""

import argparse
import csv
from pathlib import Path
from statistics import median
import subprocess


def collect(executable, number):
    data = subprocess.check_output([executable, str(number)], text=True)
    rows = {}
    for row in csv.reader(data.splitlines()):
        index, fmt, case, reuse, size, digest, iters, us = row
        key = fmt, case, reuse
        if int(index) != number or key in rows or float(us) <= 0:
            raise ValueError(f"invalid sample for {key}")
        rows[key] = (size, digest, iters, float(us))
    if len(rows) != 7 * 12 * 2:
        raise ValueError(f"incomplete round for {executable}")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--rounds", default=10, type=int)
    args = parser.parse_args()
    if args.rounds < 2:
        parser.error("need at least two rounds")
    args.output.mkdir(parents=True, exist_ok=True)
    executables = [args.before.resolve(), args.after.resolve()]
    pairs = {}
    with (args.output / "raw.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow("version round format case reuse bytes hash iters us".split())
        for number in range(args.rounds):
            order = (1, 0) if number % 2 else (0, 1)
            samples = {}
            for i in order:
                samples[i] = collect(executables[i], number)
                for key, fields in samples[i].items():
                    writer.writerow([("before", "after")[i], number, *key, *fields])
                f.flush()
            if samples[0].keys() != samples[1].keys():
                raise ValueError("case sets differ")
            for key, a in samples[0].items():
                b = samples[1][key]
                if a[:3] != b[:3]:
                    raise ValueError(f"input size, output hash or iterations differ for {key}")
                pairs.setdefault(key, []).append((a[-1], b[-1]))
    with (args.output / "summary.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow("format case reuse before after paired_percent low high wins".split())
        for key, values in sorted(pairs.items()):
            if len(values) != args.rounds:
                raise ValueError(f"missing sample for {key}")
            before, after = zip(*values)
            changes = [100 * (b / a - 1) for a, b in values]
            writer.writerow([*key, median(before), median(after),
                             round(median(changes), 2), round(min(changes), 2),
                             round(max(changes), 2), sum(d < 0 for d in changes)])


if __name__ == "__main__":
    main()
