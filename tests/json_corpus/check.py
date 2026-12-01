"""Check a local, pinned JSONTestSuite test_parsing directory."""

import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess


DUPLICATES = {"y_object_duplicated_key.json", "y_object_duplicated_key_and_value.json"}


def reject_constant(token):
    raise ValueError(f"invalid JSON number {token}")


def numeric_array(value):
    return isinstance(value, list) and all(type(n) in (int, float) for n in value)


def numbers(value):
    # Distinguish integer tokens from real tokens and preserve negative zero.
    return [n.hex() if type(n) is float else n for n in value]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("test_parsing", type=Path)
    args = parser.parse_args()
    files = sorted(args.test_parsing.glob("*.json"))
    if Counter(p.name[:2] for p in files) != {"y_": 95, "n_": 188, "i_": 35}:
        raise ValueError("expected all 318 test_parsing fixtures from the pinned revision")
    result = subprocess.run([str(args.probe.resolve()), *files], stdout=subprocess.PIPE,
                            text=True, check=True)
    rows = result.stdout.splitlines()
    if len(rows) != len(files):
        raise ValueError(f"received {len(rows)} responses for {len(files)} inputs")
    checked = optional_accepted = 0
    for path, row in zip(files, rows):
        name, status, output = row.split("\t")
        if name != path.name:
            raise ValueError(f"expected {path.name}, received {name}")
        if name in DUPLICATES:
            if status != "duplicate member":
                raise ValueError(f"{name}: expected duplicate member, received {status}")
        elif name.startswith("y_"):
            if status != "ok":
                raise ValueError(f"{name}: expected acceptance, received {status}")
            expected = json.loads(path.read_bytes(), parse_constant=reject_constant)
            if numeric_array(expected):
                if not output:
                    raise ValueError(f"{name}: missing numeric array output")
                actual = json.loads(output, parse_constant=reject_constant)
                if not numeric_array(actual) or numbers(actual) != numbers(expected):
                    raise ValueError(f"{name}: numeric array changed: {output}")
                checked += 1
            elif output:
                raise ValueError(f"{name}: decoded as a numeric array")
        elif name.startswith("n_") and status == "ok":
            raise ValueError(f"{name}: expected rejection")
        elif name.startswith("i_") and status == "ok":
            optional_accepted += 1
    if checked != 24:
        raise ValueError(f"expected 24 numeric array fixtures, checked {checked}")
    print(f"318 JSON fixtures checked, including two duplicate-key policy cases, "
          f"{optional_accepted}/35 implementation-defined inputs accepted, "
          f"{checked} numeric array outputs verified")


if __name__ == "__main__":
    main()
