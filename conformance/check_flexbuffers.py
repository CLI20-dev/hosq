#!/usr/bin/env python3
"""Verify hosq::flexbuffers::Reader and hosq::flexbuffers::Writer against
Google's official flatbuffers.flexbuffers Python implementation (bidirectional).
"""
import argparse
import importlib.util
import json
import math
from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch

from flatbuffers import flexbuffers as fb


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
    if t == "bytes":
        return bytes.fromhex(node["v"])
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
        return actual == expected and math.copysign(1, actual) == math.copysign(1, expected)
    return type(actual) is type(expected) and actual == expected


def run_probe(probe: Path, mode: str, data: bytes):
    return subprocess.run([str(probe), mode], input=data, capture_output=True)


def google_fixtures(corpus):
    """Run the pinned upstream tests and retain the wire inputs they decode."""
    path = corpus / "tests/py_flexbuffers_test.py"
    spec = importlib.util.spec_from_file_location("google_flexbuffers_tests", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    reference_loads = fb.Loads
    fixtures = {}

    def capture(buffer):
        # Some tests modify a bytearray and call Loads again on the same object.
        wire = bytes(buffer)
        expected = reference_loads(wire)
        fixtures.setdefault(wire, (test.id().split(".", 1)[1], expected))
        return expected

    result = unittest.TestResult()
    result.failfast = True
    suite = unittest.defaultTestLoader.loadTestsFromModule(module)
    with patch.object(fb, "Loads", capture):
        for group in suite:
            for test in group:
                test.run(result)
                if not result.wasSuccessful():
                    raise RuntimeError((result.failures + result.errors)[0][1])
    if not fixtures:
        raise RuntimeError("no FlexBuffers wire inputs found in upstream tests")
    return fixtures, result.testsRun, module


def check_google_suite(probe, corpus):
    fixtures, test_count, _ = google_fixtures(corpus)
    writer_inputs = set()
    for wire, (name, expected) in fixtures.items():
        result = run_probe(probe, "flexbuffers-decode", wire)
        if result.returncode:
            raise AssertionError(f"{name}: HOSQ reader: {result.stderr.decode()}")
        actual = untag(json.loads(result.stdout))
        if not equal(actual, expected):
            raise AssertionError(f"{name}: HOSQ reader: {actual!r} != {expected!r}")

        # The writer probe takes JSON values. Blobs and non-finite floats still
        # exercise the reader using their original upstream bytes.
        try:
            value = json.dumps(expected, allow_nan=False).encode()
        except (TypeError, ValueError):
            continue
        if value not in writer_inputs:
            result = run_probe(probe, "flexbuffers-encode", value)
            if result.returncode:
                raise AssertionError(f"{name}: HOSQ writer: {result.stderr.decode()}")
            actual = fb.Loads(result.stdout)
            if not equal(actual, expected):
                raise AssertionError(f"{name}: HOSQ writer: {actual!r} != {expected!r}")
            writer_inputs.add(value)
    print(f"Google FlexBuffers Python suite: {test_count} tests, "
          f"{len(fixtures)} distinct wire inputs checked by HOSQ Reader, "
          f"{len(writer_inputs)} distinct JSON values checked by HOSQ Writer")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("probe", type=Path)
    ap.add_argument("corpus", type=Path, help="Google FlatBuffers source directory")
    args = ap.parse_args()
    probe = args.probe.resolve()

    cases = [
        ("empty-map", {}),
        ("empty-vec", []),
        ("scalars", {"i": -42, "u": 100000, "f": 3.25, "b": True, "n": None, "s": "hello"}),
        ("int-widths", [-2**63, -2**31 - 1, -32769, -129, -1, 0, 127, 255, 65535, 2**32, 2**63 - 1]),
        ("unsorted-keys", {"zeta": 1, "alpha": 2, "mid": 3, "beta": 4}),
        ("nested", {
            "records": [
                {"id": i, "name": f"rec_{i}", "ok": (i % 2) == 0, "vals": [i, -i, i * 0.5]}
                for i in range(32)
            ]
        }),
        ("unicode", {"jp": "日本語😀", "esc": "line1\n\"quoted\"\\"}),
        ("typed-int-vec", [1, 2, 3, 4, 5, 6, 7, 8]),
        ("typed-float-vec", [0.5, 1.5, 2.5, 3.5]),
        ("typed-bool-vec", [True, False, True, True]),
    ]

    failures = []
    passed = 0
    for name, doc in cases:
        # 1) Official flatbuffers.flexbuffers.Dumps -> hosq::flexbuffers::Reader
        official_bytes = bytes(fb.Dumps(doc))
        dec = run_probe(probe, "flexbuffers-decode", official_bytes)
        if dec.returncode != 0:
            failures.append((f"{name}/decode-official", dec.stderr.decode().strip()))
            continue
        actual = untag(json.loads(dec.stdout.decode()))
        if not equal(actual, doc):
            failures.append((f"{name}/decode-official", f"actual={actual!r} expected={doc!r}"))
            continue

        # 2) hosq::flexbuffers::Writer -> Official flatbuffers.flexbuffers.Loads
        enc = run_probe(probe, "flexbuffers-encode", json.dumps(doc).encode())
        if enc.returncode != 0:
            failures.append((f"{name}/encode-hosq", enc.stderr.decode().strip()))
            continue
        try:
            loaded = fb.Loads(enc.stdout)
        except Exception as exc:
            failures.append((f"{name}/official-loads", f"{exc}"))
            continue
        if not equal(loaded, doc):
            failures.append((f"{name}/official-loads", f"loaded={loaded!r} expected={doc!r}"))
            continue
        passed += 1

    print(f"FlexBuffers official flatbuffers interop: {passed}/{len(cases)} bidirectional cases passed")
    check_google_suite(probe, args.corpus)
    if failures:
        for k, msg in failures:
            print(f"  FAIL {k}: {msg}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
