#!/usr/bin/env python3
"""Verify hosq::yaml::Reader and hosq::yaml::Writer against:
1. Bidirectional interoperability with PyYAML (yaml.safe_load / yaml.safe_dump)
2. Official yaml/yaml-test-suite corpus (reporting exact pass / unsupported /
   fail breakdown and requiring rejection of every marked error case)
"""
import argparse
import json
import math
from pathlib import Path
import subprocess
import sys

import yaml


def untag(node):
    t = node["t"]
    if t == "null":
        return None
    if t in ("bool", "int", "uint", "str"):
        return node["v"]
    if t == "float":
        v = node["v"]
        if v == "nan":
            return float("nan")
        if v == "inf":
            return float("inf")
        if v == "-inf":
            return float("-inf")
        return float(v)
    if t == "arr":
        return [untag(x) for x in node["v"]]
    if t == "obj":
        return {untag(k): untag(v) for k, v in node["v"]}
    raise ValueError(f"unknown tag: {t}")


def equal(actual, expected):
    if isinstance(expected, dict):
        return (
            isinstance(actual, dict)
            and actual.keys() == expected.keys()
            and all(equal(actual[k], expected[k]) for k in expected)
        )
    if isinstance(expected, list):
        return (
            isinstance(actual, list)
            and len(actual) == len(expected)
            and all(equal(a, b) for a, b in zip(actual, expected))
        )
    if isinstance(expected, bool):
        return type(actual) is bool and actual == expected
    if isinstance(expected, int):
        return type(actual) is int and actual == expected
    if isinstance(expected, float):
        if not isinstance(actual, float):
            return False
        if math.isnan(expected):
            return math.isnan(actual)
        return actual == expected
    return type(actual) is type(expected) and actual == expected


def run_probe(probe: Path, mode: str, data: bytes):
    return subprocess.run([str(probe), mode], input=data, capture_output=True)


def check_interop(probe: Path):
    docs = [
        {"id": 1, "name": "alice", "ok": True, "none": None, "ratio": 2.5},
        {"nested": {"items": [{"k": 1}, {"k": 2}], "empty_map": {}, "empty_arr": []}},
        [{"a": i, "b": f"str_{i}"} for i in range(20)],
        {"unicode": "日本語😀", "escapes": "a\nb\t\"\\"},
        {"true": "reserved_key", "null": "another"},
    ]
    failures = []
    for idx, doc in enumerate(docs):
        # hosq::yaml::Writer -> PyYAML safe_load
        enc = run_probe(probe, "yaml-encode", json.dumps(doc).encode())
        if enc.returncode != 0:
            failures.append((f"enc-{idx}", enc.stderr.decode().strip()))
            continue
        loaded = yaml.safe_load(enc.stdout.decode("utf-8"))
        if not equal(loaded, doc):
            failures.append((f"pyyaml-load-{idx}", f"loaded={loaded!r} expected={doc!r}"))
            continue
        # PyYAML safe_dump -> hosq::yaml::Reader
        dumped = yaml.safe_dump(doc, sort_keys=False, allow_unicode=True).encode("utf-8")
        dec = run_probe(probe, "yaml-decode", dumped)
        if dec.returncode != 0:
            failures.append((f"dec-pyyaml-{idx}", f"{dec.stderr.decode().strip()} | yaml={dumped!r}"))
            continue
        actual = untag(json.loads(dec.stdout.decode()))
        if not equal(actual, doc):
            failures.append((f"dec-pyyaml-eq-{idx}", f"actual={actual!r} expected={doc!r}"))
            continue
    return len(docs), failures


def check_yaml_test_suite(probe: Path, corpus: Path):
    # Locate all test directories containing in.yaml.
    cases = sorted(p.parent for p in corpus.rglob("in.yaml"))
    valid_pass = 0
    valid_rejected = set()
    no_reference_accepted = 0
    no_reference_rejected = 0
    mismatches = set()
    error_rejected = 0
    invalid_failures = []
    error_total = 0
    crashes = []

    for case_dir in cases:
        case_id = str(case_dir.relative_to(corpus))
        raw = (case_dir / "in.yaml").read_bytes()
        is_error = (case_dir / "error").exists()
        json_file = case_dir / "in.json"
        res = run_probe(probe, "yaml-decode", raw)
        if is_error:
            error_total += 1
        if res.returncode < 0:
            crashes.append((case_id, f"signal {-res.returncode}"))
            continue
        if is_error:
            if res.returncode == 1:
                error_rejected += 1
            else:
                reason = "accepted" if res.returncode == 0 else f"unexpected exit {res.returncode}"
                invalid_failures.append((case_id, reason))
            continue
        try:
            expected_text = json_file.read_text(encoding="utf-8").strip()
            expected = json.loads(expected_text)
        except (FileNotFoundError, json.JSONDecodeError):
            # Cases without a single JSON reference still exercise the reader.
            if res.returncode == 0:
                no_reference_accepted += 1
            elif res.returncode == 1:
                no_reference_rejected += 1
            else:
                crashes.append((case_id, f"unexpected exit {res.returncode}"))
            continue
        if case_id == "UGM3":
            # Both YAML prices have a .00 suffix. The upstream JSON drops it.
            # Preserve their YAML float type as well as the reference values.
            for product in expected["product"]:
                product["price"] = float(product["price"])
        if res.returncode == 1:
            valid_rejected.add(case_id)
        elif res.returncode != 0:
            crashes.append((case_id, f"unexpected exit {res.returncode}"))
        elif equal(untag(json.loads(res.stdout)), expected):
            valid_pass += 1
        else:
            mismatches.add(case_id)

    return {
        "total_cases": len(cases),
        "valid_pass": valid_pass,
        "valid_rejected": valid_rejected,
        "mismatches": mismatches,
        "no_reference_accepted": no_reference_accepted,
        "no_reference_rejected": no_reference_rejected,
        "error_rejected": error_rejected,
        "error_total": error_total,
        "invalid_failures": invalid_failures,
        "crashes": crashes,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("probe", type=Path)
    ap.add_argument("corpus", type=Path, help="Path to yaml-test-suite data branch root")
    args = ap.parse_args()
    probe = args.probe.resolve()

    interop_total, interop_failures = check_interop(probe)
    suite = check_yaml_test_suite(probe, args.corpus)

    print(
        f"YAML PyYAML interop: {interop_total - len(interop_failures)}/{interop_total} passed"
    )
    print(
        f"YAML yaml-test-suite ({suite['total_cases']} cases): "
        f"valid single-doc matched={suite['valid_pass']}, "
        f"valid rejected={len(suite['valid_rejected'])}, value mismatches={len(suite['mismatches'])}, "
        f"error-cases rejected={suite['error_rejected']}/{suite['error_total']}, "
        f"no single JSON reference (accepted={suite['no_reference_accepted']}, "
        f"rejected={suite['no_reference_rejected']}), crashes={len(suite['crashes'])}"
    )

    rejected = suite["valid_rejected"]
    if not suite["error_total"]:
        sys.exit("YAML corpus contains no error cases")
    if interop_failures or suite["invalid_failures"] or suite["crashes"] or suite["mismatches"] or rejected:
        for case in sorted(suite["mismatches"]):
            print(f"  WRONG VALUE {case}", file=sys.stderr)
        for case in sorted(rejected):
            print(f"  NEW REJECTION {case}", file=sys.stderr)
        for k, msg in interop_failures:
            print(f"  INTEROP FAIL {k}: {msg}", file=sys.stderr)
        for k, msg in suite["invalid_failures"]:
            print(f"  INVALID CASE {k}: {msg}", file=sys.stderr)
        for k, msg in suite["crashes"]:
            print(f"  CRASH {k}: {msg}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
