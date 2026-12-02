"""Validate the BSON wire inputs in the MongoDB BSON corpus."""

from collections import Counter
import json
from pathlib import Path
import subprocess
import sys


# MongoDB permits these encodings. HOSQ requires sequential array indices
# and alphabetically ordered regex flags.
STRICT_REJECTIONS = {
    ("array.json", "Single Element Array with index set incorrectly to empty string"),
    ("array.json", "Single Element Array with index set incorrectly to ab"),
    ("array.json", "Multi Element Array with duplicate indexes"),
    ("regex.json", "flags not alphabetized"),
}


def main(runner, corpus):
    counts = Counter()

    def check(path, case, field, expected_status):
        raw = bytes.fromhex(case[field])
        proc = subprocess.run([runner, "bson", "__validate__"], input=raw, capture_output=True)
        if proc.returncode != expected_status:
            raise ValueError(f"{path.name}, {case['description']}, {field}: "
                             f"expected exit {expected_status}, got {proc.returncode}: {proc.stderr!r}")
        counts[field, expected_status] += 1

    for path in sorted((corpus / "source/bson-corpus/tests").glob("*.json")):
        group = json.loads(path.read_text())
        for case in group.get("valid", []):
            check(path, case, "canonical_bson", 0)
            if "converted_bson" in case:
                check(path, case, "converted_bson", 0)
            if "degenerate_bson" in case:
                expected = 2 if (path.name, case["description"]) in STRICT_REJECTIONS else 0
                check(path, case, "degenerate_bson", expected)
        for case in group.get("decodeErrors", []):
            check(path, case, "bson", 2)
        counts["parseErrors"] += len(group.get("parseErrors", []))
    if not counts["canonical_bson", 0] or not counts["bson", 2]:
        raise ValueError("missing BSON corpus inputs")
    print(f"BSON corpus: {counts['canonical_bson', 0]} canonical and {counts['converted_bson', 0]} converted "
          f"documents accepted, {counts['bson', 2]} decode errors and {counts['degenerate_bson', 2]} "
          f"noncanonical documents rejected; {counts['parseErrors']} text parse cases outside the wire API")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]))
