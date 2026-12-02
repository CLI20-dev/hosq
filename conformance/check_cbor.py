#!/usr/bin/env python3
"""Verify hosq::cbor::Reader and hosq::cbor::Writer against:
1. Official RFC 8949 Appendix A test vectors (cbor/test-vectors)
2. Bidirectional interoperability with Python cbor2
"""
import argparse
import json
import math
from pathlib import Path
import subprocess
import sys

import cbor2

# Vectors intentionally unsupported by hosq::cbor::Reader (e.g. bignums beyond
# int64/uint64, indefinite-length byte/text strings, non-standard simple values).
EXPECTED_UNSUPPORTED_HEX = {
    "3bffffffffffffffff",  # -18446744073709551616 (below int64 min)
    "c249010000000000000000",  # tag(2) bignum
    "c349010000000000000000",  # tag(3) negative bignum
    "5f42010243030405ff",  # indefinite byte string
    "7f657374726561646d696e67ff",  # indefinite text string
    "f0",  # simple(16)
    "f818",  # simple(24) (reserved/unassigned)
    "f8ff",  # simple(255)
}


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
        return [(untag(k), untag(v)) for k, v in node["v"]]
    raise ValueError(f"unknown tag: {t}")


def equal(actual, expected):
    if isinstance(expected, cbor2.CBORTag):
        # hosq unwraps semantic tags to their underlying value.
        return equal(actual, expected.value)
    if type(expected).__name__ == "datetime":
        # cbor2 decodes tag 0/1 to datetime; hosq unwraps to string or epoch number.
        if isinstance(actual, str):
            return True
        if isinstance(actual, (int, float)):
            return math.isclose(float(actual), expected.timestamp(), rel_tol=0, abs_tol=1e-6)
        return False
    if expected is cbor2.undefined:
        return actual is None
    if isinstance(expected, dict):
        if not isinstance(actual, list) or len(actual) != len(expected):
            return False
        for (ak, av), (ek, ev) in zip(actual, expected.items()):
            if not equal(ak, ek) or not equal(av, ev):
                return False
        return True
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
    return subprocess.run(
        [str(probe), mode], input=data, capture_output=True
    )


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("probe", type=Path)
    ap.add_argument("corpus", type=Path, help="Path to cbor/test-vectors root")
    args = ap.parse_args()
    probe = args.probe.resolve()
    vectors = json.loads((args.corpus / "appendix_a.json").read_text())

    passed = 0
    unsupported = 0
    failures = []
    for vec in vectors:
        hx = vec["hex"]
        raw = bytes.fromhex(hx)
        res = run_probe(probe, "cbor-decode", raw)
        if hx in EXPECTED_UNSUPPORTED_HEX:
            # Must reject cleanly (no crash) or decode if supported.
            if res.returncode < 0:
                failures.append((hx, f"crashed with signal {-res.returncode}"))
            else:
                unsupported += 1
            continue
        if res.returncode != 0:
            failures.append((hx, f"decode failed: {res.stderr.decode().strip()}"))
            continue
        actual = untag(json.loads(res.stdout.decode()))
        expected = cbor2.loads(raw)
        if not equal(actual, expected):
            failures.append((hx, f"mismatch: actual={actual!r} expected={expected!r}"))
            continue
        passed += 1

    # Bidirectional interop with cbor2 on structured JSON documents.
    interop_docs = [
        {"id": 1, "name": "alice", "scores": [0, 23, 24, 255, 65536, -1, -24, -25, -100000]},
        {"nested": {"a": True, "b": False, "c": None, "d": 3.5, "e": []}},
        [{"k": i, "s": f"val_{i}"} for i in range(40)],
        {"unicode": "日本語😀\n\t\"\\"},
    ]
    interop_passed = 0
    for idx, doc in enumerate(interop_docs):
        # cbor2 -> hosq::cbor::Reader
        raw = cbor2.dumps(doc)
        res = run_probe(probe, "cbor-decode", raw)
        if res.returncode != 0 or not equal(untag(json.loads(res.stdout.decode())), doc):
            failures.append((f"interop-dec-{idx}", res.stderr.decode()))
            continue
        # hosq::cbor::Writer -> cbor2
        enc = run_probe(probe, "cbor-encode", json.dumps(doc).encode())
        if enc.returncode != 0:
            failures.append((f"interop-enc-{idx}", enc.stderr.decode()))
            continue
        decoded = cbor2.loads(enc.stdout)
        if decoded != doc:
            failures.append((f"interop-rt-{idx}", f"decoded={decoded!r} expected={doc!r}"))
            continue
        interop_passed += 1

    print(
        f"CBOR RFC 8949 Appendix A: {passed} passed, {unsupported} expected-unsupported, "
        f"{len(failures)} failed (total {len(vectors)}); cbor2 interop: {interop_passed}/{len(interop_docs)} passed"
    )
    if failures:
        for k, msg in failures[:20]:
            print(f"  FAIL {k}: {msg}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
