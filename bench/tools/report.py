"""Measure all read/write adapters on paired seeds, and plot the distributions."""
import argparse
import csv
import json
import os
from pathlib import Path
import statistics
import subprocess
from collections import defaultdict

REFERENCES = {
    "json": "nlohmann-json", "toml": "toml++", "yaml": "rapidyaml",
    "msgpack": "msgpack-cxx", "bson": "libbson", "cbor": "libcbor",
    "flexbuffers": "flatbuffers",
}
# Fixed before timing. The other formats compare readers that both check text.
DOM_TRUSTED = ("yaml", "msgpack", "cbor", "flexbuffers")
DOM_PEERS = {**REFERENCES, "json": "yyjson", "bson": "libbson-utf8"}
LABELS = ("hosq", "hosq-dom", "glaze", "glaze-generic", "reference", "yyjson")
UNITS = {"ns": .001, "us": 1, "ms": 1000, "s": 1_000_000}
JSON_DOCUMENTS = ("service-config", "station-window", "order-ledger",
                  "translation-map", "route-network", "natural-earth", "geonames")


def compare_json_inputs(args):
    """Keep a paired original/seeded control separate from the format matrix."""
    raw = args.output / "raw" / "json-inputs"
    raw.mkdir(parents=True, exist_ok=True)
    pattern = "^(" + "|".join(JSON_DOCUMENTS) + ")/read-fresh/(hosq-dom|yyjson)$"
    for seed in range(args.seeds):
        for mode in (("original", "seeded") if seed % 2 == 0 else ("seeded", "original")):
            env = os.environ.copy()
            env.pop("HOSQ_BENCH_SEED", None)
            if mode == "seeded":
                env["HOSQ_BENCH_SEED"] = str(seed)
            path = raw / f"{mode}-{seed}.json"
            subprocess.run([
                args.bin_dir.resolve() / "hosq_bench_json",
                f"--benchmark_filter={pattern}", f"--benchmark_min_time={args.min_time}",
                f"--benchmark_repetitions={args.repetitions}",
                "--benchmark_enable_random_interleaving=true",
                "--benchmark_report_aggregates_only=false",
                f"--benchmark_out={path}", "--benchmark_out_format=json",
            ], env=env, stdout=subprocess.DEVNULL, check=True)
            counts = defaultdict(int)
            for row in json.loads(path.read_text())["benchmarks"]:
                if row.get("error_occurred"):
                    raise ValueError(f"{path}: {row['error_message']}")
                if row["run_type"] == "iteration":
                    counts[row["run_name"]] += 1
            if counts != {f"{case}/read-fresh/{lib}": args.repetitions
                          for case in JSON_DOCUMENTS for lib in ("hosq-dom", "yyjson")}:
                raise ValueError(f"{path}: unexpected JSON input control sample counts")


def labels_for(case, mode):
    if mode == "read-fresh":
        typed = ("yyjson-typed",) if case in ("natural-earth", "geonames") else ()
        return (*LABELS, *typed, "hosq-trusted", "hosq-dom-trusted", "libbson-utf8")
    return (*LABELS, "hosq-write-trusted", "hosq-dom-write-trusted")


def supported(fmt, label):
    if label == "hosq-dom-trusted":
        return fmt in DOM_TRUSTED or fmt == "toml"
    if label == "libbson-utf8":
        return fmt == "bson"
    if label == "hosq-trusted":
        return fmt in ("toml", "yaml", "msgpack", "cbor", "bson")
    if label in ("yyjson", "yyjson-typed"):
        return fmt == "json"
    if fmt == "flexbuffers":
        return label not in ("glaze", "glaze-generic")
    return (fmt, label) != ("bson", "glaze-generic")


def include_column(fmt, label):
    """Keep unsupported baseline cells as N/A and omit absent optional series."""
    return label in ("glaze", "glaze-generic") or supported(fmt, label)


def collect(args, cases):
    raw = args.output / "raw"
    raw.mkdir(parents=True, exist_ok=True)
    samples = defaultdict(list)
    for seed in range(args.seeds):
        for fmt, reference in REFERENCES.items():
            path = raw / f"{fmt}-{seed}.json"
            subprocess.run([
                args.bin_dir.resolve() / f"hosq_bench_{fmt}",
                f"--benchmark_min_time={args.min_time}",
                f"--benchmark_repetitions={args.repetitions}",
                "--benchmark_enable_random_interleaving=true",
                "--benchmark_report_aggregates_only=false",
                f"--benchmark_out={path}", "--benchmark_out_format=json",
            ], env={**os.environ, "HOSQ_BENCH_SEED": str(seed)},
               stdout=subprocess.DEVNULL, check=True)
            report = json.loads(path.read_text())
            counts = defaultdict(int)
            for row in report["benchmarks"]:
                if row.get("error_occurred"):
                    raise ValueError(f"{fmt}: {row['name']}: {row['error_message']}")
                if row.get("run_type") == "aggregate":
                    continue
                case, mode, lib = row.get("run_name", row["name"]).split("/")[:3]
                label = "reference" if lib == reference else lib
                digest = report["context"][f"wire-{case}"]
                samples[fmt, case, mode, label, digest].append(row["cpu_time"] * UNITS[row["time_unit"]])
                counts[case, mode, label] += 1
            expected = {(case, mode, label): args.repetitions for case in cases[fmt]
                        for mode in ("read-fresh", "write-fresh")
                        for label in labels_for(case, mode) if supported(fmt, label)}
            if counts != expected:
                raise ValueError(f"{fmt}, seed={seed}: unexpected benchmark sample counts")
    return samples


def summarize(args, cases, samples):
    from matplotlib import pyplot as plt
    from matplotlib.lines import Line2D

    colors = plt.get_cmap("tab10").colors
    rows = []
    for case in sorted(set().union(*cases.values())):
        for mode in ("read-fresh", "write-fresh"):
            labels = labels_for(case, mode)
            formats = [(fmt, ref) for fmt, ref in REFERENCES.items() if case in cases[fmt]]
            fig, grid = plt.subplots(len(formats), 1, figsize=(9, 3 if len(formats) == 1 else 10),
                                     layout="constrained", squeeze=False)
            axes = grid[:, 0]
            for ax, (fmt, ref) in zip(axes, formats):
                groups = {label: [statistics.median(v) for (f, c, m, l, _), v in samples.items()
                                  if (f, c, m, l) == (fmt, case, mode, label)] for label in labels}
                times = [x for group in groups.values() for x in group]
                lo, hi = min(times), max(times)
                lo, hi = lo * .98, hi * 1.02
                bins = [lo * (hi / lo) ** (i / 32) for i in range(33)]
                for color, (label, values) in zip(colors, groups.items()):
                    if not include_column(fmt, label):
                        continue
                    rows.append((fmt, case, mode, ref if label == "reference" else label,
                                 len(values), statistics.median(values) if values else "N/A"))
                    if values:
                        ax.hist(values, bins=bins, histtype="step", color=color, linewidth=1.6)
                ax.set_xscale("log")
                ax.set_ylabel(fmt)
                ax.grid(axis="x", alpha=.2)
            axes[-1].set_xlabel("Median CPU time per distinct input (µs/document)")
            fig.suptitle(f"{case} · {mode} · {args.seeds} seeds × {args.repetitions} repetitions")
            axes[0].legend(handles=[Line2D([], [], color=c, label=l) for c, l in zip(colors, labels)],
                           loc="upper right", ncols=3, fontsize=8)
            fig.savefig(args.output / f"{case}-{mode}.png", dpi=140)
            plt.close(fig)
    with (args.output / "summary.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(("format", "case", "operation", "library", "distinct_inputs", "median_cpu_us"))
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin_dir", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--seeds", type=int, default=32)
    parser.add_argument("--repetitions", type=int, default=5)
    parser.add_argument("--min-time", default="0.05s")
    args = parser.parse_args()
    if min(args.seeds, args.repetitions) < 1:
        parser.error("seeds and repetitions must be positive")
    # The executables read generated fixtures outside the source tree.
    cases = {fmt: [] for fmt in REFERENCES}
    for line in (Path(__file__).resolve().parents[1] / "support/inputs.sha256").read_text().splitlines():
        fmt, case, filename = Path(line.split("  ", 1)[1]).parts
        if filename != f"input.{fmt}" or case in cases[fmt]:
            raise ValueError(f"Invalid fixture entry: {line}")
        cases[fmt].append(case)
    summarize(args, cases, collect(args, cases))
    compare_json_inputs(args)


if __name__ == "__main__":
    main()
