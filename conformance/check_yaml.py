#!/usr/bin/env python3
"""Verify hosq::yaml::Reader and hosq::yaml::Writer against:
1. Bidirectional interoperability with PyYAML (yaml.safe_load / yaml.safe_dump)
2. Official yaml/yaml-test-suite corpus (reporting exact pass / unsupported /
   fail breakdown and requiring rejection of every marked error case)
"""
import argparse
import json
import math
import re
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


def reference_nodes(lines):
    """Project upstream events onto the reader's expanded node stream."""
    nodes = []
    anchors = {}
    ends = {}
    containers = []
    escapes = {"n": "\n", "t": "\t", "r": "\r", "b": "\b", "\\": "\\"}
    for line in lines:
        kind = line[:4]
        if kind in ("+STR", "-STR", "+DOC", "-DOC"):
            continue
        if kind == "=ALI":
            begin = anchors[line.removeprefix("=ALI *")]
            nodes.extend(nodes[begin:ends[begin]])
            continue
        if kind in ("-SEQ", "-MAP"):
            nodes.append([kind, ""])
            begin, anchor = containers.pop()
        else:
            match = re.fullmatch(
                r"(\+MAP|\+SEQ|=VAL)(?: \[\]| \{\})?(?: &(\S+))?(?: <([^>]+)>)?"
                r"(?: ([:'\"|>])(.*))?", line
            )
            if not match:
                raise ValueError(f"unknown upstream YAML event {line!r}")
            kind, anchor, tag, style, scalar = match.groups()
            begin = len(nodes)
            if anchor:
                anchors[anchor] = begin
            node = [kind, tag or ""]
            nodes.append(node)
            if kind != "=VAL":
                containers.append((begin, anchor))
                continue
            if style is None:
                raise ValueError(f"missing scalar style in {line!r}")
            node.append(re.sub(r"\\(.)", lambda m: escapes[m[1]], scalar))
        if anchor:
            ends[begin] = len(nodes)
    return nodes


def reference_stream(lines):
    events = []
    for index, line in enumerate(lines):
        if line.startswith("+DOC"):
            start = index + 1
            events.append(["+DOC"])
        elif line.startswith("-DOC"):
            events.extend(reference_nodes(lines[start:index]))
            events.append(["-DOC"])
    return events


def check_yaml_test_suite(probe: Path, corpus: Path):
    # Locate all test directories containing in.yaml.
    cases = sorted(p.parent for p in corpus.rglob("in.yaml"))
    valid_pass = 0
    valid_rejected = set()
    event_matches = 0
    stream_matches = 0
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
        stream = run_probe(probe, "yaml-stream", raw)
        if is_error:
            error_total += 1
        if res.returncode not in (0, 1) or stream.returncode not in (0, 1):
            crashes.append((case_id, f"document exit {res.returncode}, stream exit {stream.returncode}"))
            continue
        if is_error:
            if res.returncode == stream.returncode == 1:
                error_rejected += 1
            else:
                invalid_failures.append((case_id, f"document exit {res.returncode}, stream exit {stream.returncode}"))
            continue
        if stream.returncode:
            valid_rejected.add(case_id)
            continue
        lines = (case_dir / "test.event").read_text(encoding="utf-8").splitlines()
        expected_stream = reference_stream(lines)
        if [json.loads(line) for line in stream.stdout.splitlines()] != expected_stream:
            mismatches.add(case_id)
            continue
        if expected_stream.count(["+DOC"]) != 1:
            if res.returncode == 0:
                mismatches.add(case_id)
            else:
                stream_matches += 1
            continue
        if res.returncode:
            valid_rejected.add(case_id)
            continue
        try:
            expected = json.loads(json_file.read_text(encoding="utf-8"))
        except (FileNotFoundError, json.JSONDecodeError):
            event_matches += 1
            continue
        if case_id == "UGM3":
            # Both YAML prices have a .00 suffix. The upstream JSON drops it.
            # Preserve their YAML float type as well as the reference values.
            for product in expected["product"]:
                product["price"] = float(product["price"])
        if equal(untag(json.loads(res.stdout)), expected):
            valid_pass += 1
        else:
            mismatches.add(case_id)

    return {
        "total_cases": len(cases),
        "valid_pass": valid_pass,
        "valid_rejected": valid_rejected,
        "mismatches": mismatches,
        "event_matches": event_matches,
        "stream_matches": stream_matches,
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
        f"valid single-doc matched={suite['valid_pass'] + suite['event_matches']} "
        f"(JSON values={suite['valid_pass']}, node streams={suite['event_matches']}), "
        f"valid rejected={len(suite['valid_rejected'])}, value mismatches={len(suite['mismatches'])}, "
        f"error-cases rejected={suite['error_rejected']}/{suite['error_total']}, "
        f"empty or multi-document streams matched={suite['stream_matches']}, crashes={len(suite['crashes'])}"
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
