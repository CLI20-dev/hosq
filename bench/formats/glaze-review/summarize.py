"""Summarize matched timings; intervals estimate run-to-run noise only."""
import csv
import random
import statistics as st
import sys
from collections import defaultdict
from pathlib import Path


def run(timing_dir):
    w = csv.writer(sys.stdout, lineterminator="\n")
    w.writerow(("case", "mode", "trials", "h_us_median", "g_us_median",
                "h_bytes", "g_bytes", "h_over_g_median", "bootstrap_95_lo",
                "bootstrap_95_hi"))
    for path in sorted(timing_dir.glob("*.csv")):
        cases = defaultdict(list)
        with path.open() as source:
            for row in csv.DictReader(source):
                cases[row["mode"]].append(row)
        for mode, rows in sorted(cases.items()):
            ht = [float(r["hosq_us"]) for r in rows]
            gt = [float(r["glaze_us"]) for r in rows]
            ratios = [h / g for h, g in zip(ht, gt, strict=True)]
            rng = random.Random(55370)
            interval = sorted(st.median(rng.choices(ratios, k=len(ratios)))
                              for _ in range(4000))
            w.writerow((path.stem, mode, len(rows), f"{st.median(ht):.3f}",
                        f"{st.median(gt):.3f}", rows[0]["hosq_bytes"],
                        rows[0]["glaze_bytes"], f"{st.median(ratios):.4f}",
                        f"{interval[100]:.4f}", f"{interval[3900]:.4f}"))


if __name__ == "__main__":
    run(Path(sys.argv[1]))
