"""Run the same Google Benchmark modes and report median CPU microseconds."""

import argparse
import csv
import json
import statistics
import subprocess
from collections import defaultdict
from pathlib import Path

REFERENCES = {
    "json": "nlohmann-json",
    "bson": "libbson",
    "cbor": "libcbor",
    "msgpack": "msgpack-cxx",
    "toml": "toml++",
    "yaml": "rapidyaml",
    "flexbuffers": "flatbuffers",
}
CASES = (
    "mixed-types",
    "sparse-short",
    "long-mixed64",
    "escaped-text",
    "long-ascii",
    "long-escaped",
    "long-unicode",
)
MODES = ("read-fresh", "write-fresh")
UNITS_US = {"ns": 0.001, "us": 1, "ms": 1000, "s": 1000000}


def run(binary, output, repetitions, min_time):
    subprocess.run(
        [
            str(binary.resolve()),
            f"--benchmark_min_time={min_time}",
            f"--benchmark_repetitions={repetitions}",
            "--benchmark_enable_random_interleaving=true",
            "--benchmark_report_aggregates_only=false",
            f"--benchmark_out={output.resolve()}",
            "--benchmark_out_format=json",
        ],
        stdout=subprocess.DEVNULL,
        check=True,
    )
    values = defaultdict(list)
    for row in json.loads(output.read_text())["benchmarks"]:
        if row.get("error_occurred"):
            raise RuntimeError(f"{binary.name}: {row['name']}: {row['error_message']}")
        if row.get("run_type") == "aggregate":
            continue
        case, mode, library = row.get("run_name", row["name"]).split("/")[:3]
        values[case, mode, library].append(row["cpu_time"] * UNITS_US[row["time_unit"]])
    return values


def cell(values, key, required, repetitions):
    samples = values.get(key)
    if not samples and not required:
        return "N/A"
    if not samples or len(samples) != repetitions:
        raise ValueError(f"{key}: expected {repetitions} samples, got {len(samples or [])}")
    return f"{statistics.median(samples):.3f}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("output_dir", type=Path)
    parser.add_argument("--repetitions", type=int, default=7)
    parser.add_argument("--min-time", default="0.05s")
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    columns = ("Format", "Input", "Operation", "HOSQ µs", "Glaze µs",
               "Reference", "Reference µs")
    rows = []
    for fmt, ref in REFERENCES.items():
        values = run(args.build_dir / f"hosq_bench_{fmt}",
                     args.output_dir / f"{fmt}.json",
                     args.repetitions, args.min_time)
        for case in CASES:
            for mode in MODES:
                def value(library, required=True):
                    return cell(values, (case, mode, library), required,
                                args.repetitions)

                rows.append((fmt, case, mode, value("hosq"),
                             value("glaze", fmt != "flexbuffers"), ref,
                             value(ref)))
    with (args.output_dir / "table.csv").open("w", newline="") as output:
        writer = csv.writer(output)
        writer.writerow(columns)
        writer.writerows(rows)
    with (args.output_dir / "table.md").open("w") as output:
        print("| " + " | ".join(columns) + " |", file=output)
        print("| --- | --- | --- | ---: | ---: | --- | ---: |", file=output)
        for row in rows:
            print("| " + " | ".join(row) + " |", file=output)


if __name__ == "__main__":
    main()
