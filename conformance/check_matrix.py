#!/usr/bin/env python3
"""Check typed and schema-free document round-trips across all seven formats."""

from __future__ import annotations

import math
import pathlib
import subprocess
import sys
from collections import defaultdict
from typing import Any

from matrix_cases import MATRIX_DIR, load_generated
from matrix_codecs import CODEC_PROFILES, FORMATS, materialize_py, ref_decode, required_capabilities


def semantic_equal(expected: Any, actual: Any, path: str = "$") -> str | None:
    if expected is None:
        return None if actual is None else f"{path}: expected None, got {actual!r}"
    if isinstance(expected, bool):
        if isinstance(actual, bool) and actual == expected:
            return None
        return f"{path}: expected bool {expected!r}, got {actual!r}"
    if isinstance(expected, int):
        if isinstance(actual, int) and not isinstance(actual, bool) and actual == expected:
            return None
        return f"{path}: expected int {expected!r}, got {actual!r}"
    if isinstance(expected, float):
        if not isinstance(actual, (int, float)) or isinstance(actual, bool):
            return f"{path}: expected float {expected!r}, got {actual!r}"
        af = float(actual)
        if math.isnan(expected):
            return None if math.isnan(af) else f"{path}: expected NaN, got {af!r}"
        if math.isinf(expected):
            return None if af == expected else f"{path}: expected {expected!r}, got {af!r}"
        return None if af == expected else f"{path}: expected {expected!r}, got {af!r}"
    if isinstance(expected, bytes):
        if isinstance(actual, (bytes, bytearray)) and bytes(actual) == expected:
            return None
        return f"{path}: expected bytes {expected.hex()}, got {actual!r}"
    if isinstance(expected, str):
        if isinstance(actual, str) and actual == expected:
            return None
        return f"{path}: expected str {expected!r}, got {actual!r}"
    if isinstance(expected, list):
        if not isinstance(actual, list) or len(actual) != len(expected):
            return f"{path}: expected list len {len(expected)}, got {actual!r}"
        for i, (e, a) in enumerate(zip(expected, actual)):
            diff = semantic_equal(e, a, f"{path}[{i}]")
            if diff:
                return diff
        return None
    if isinstance(expected, dict):
        if not isinstance(actual, dict) or set(actual.keys()) != set(expected.keys()):
            return f"{path}: expected keys {set(expected.keys())}, got {set(actual.keys()) if isinstance(actual, dict) else actual!r}"
        for k in expected:
            diff = semantic_equal(expected[k], actual[k], f"{path}.{k}")
            if diff:
                return diff
        return None
    return f"{path}: unsupported expected type {type(expected)}"


def check_roundtrip(runner: str, fmt: str, target: str, payload: bytes, expected: Any) -> str | None:
    proc = subprocess.run([runner, fmt, target], input=payload, capture_output=True)
    if proc.returncode:
        detail = proc.stderr.decode("utf-8", errors="replace").strip()
        return f"{target} failed (rc={proc.returncode}): {detail}"
    try:
        actual = ref_decode(fmt, proc.stdout)
    except Exception as exc:
        return f"{target} produced an invalid {fmt} document: {exc}"
    return semantic_equal(expected, actual)


def has_nonstring_key(value: Any) -> bool:
    if isinstance(value, dict):
        return any(not isinstance(k, str) or has_nonstring_key(v) for k, v in value.items())
    return isinstance(value, list) and any(has_nonstring_key(v) for v in value)


def check_rejection(runner: str, fmt: str, target: str, payload: bytes, *, code: str | None = None) -> str | None:
    proc = subprocess.run([runner, fmt, target], input=payload, capture_output=True)
    # matrix_runner returns 2 only when hosq::parse rejects the input.
    if proc.returncode == 2:
        if code and not proc.stderr.startswith(f"decode error: {code}:".encode()):
            return f"{target} expected {code!r}, got {proc.stderr!r}"
        return None
    if proc.returncode == 0:
        return f"{target} accepted the input"
    detail = proc.stderr.decode("utf-8", errors="replace").strip()
    return f"{target} exited with {proc.returncode}, expected decode rejection (2): {detail}"


def main() -> int:
    if len(sys.argv) not in (2, 3):
        print("usage: check_matrix.py <matrix_runner_binary_or_directory> [generated_dir]", file=sys.stderr)
        return 1

    runner_path = pathlib.Path(sys.argv[1]).resolve()
    runners = {fmt: str(runner_path / fmt if runner_path.is_dir() else runner_path) for fmt in FORMATS}
    path = pathlib.Path(sys.argv[2]) if len(sys.argv) >= 3 else MATRIX_DIR / "generated"
    doc = load_generated(path)
    cases = doc["valid"]

    # stats[suite][fmt] = [passed, skipped, failed]
    stats: dict[str, dict[str, list[int]]] = defaultdict(
        lambda: {fmt: [0, 0, 0] for fmt in FORMATS}
    )
    totals: dict[str, list[int]] = {fmt: [0, 0, 0] for fmt in FORMATS}
    failures: list[str] = []

    dom_stats = {fmt: [0, 0] for fmt in FORMATS}
    dom_key_rejections = 0

    def check_dom(fmt: str, cid: str, payload: bytes, expected: Any, *, reject: bool = False) -> None:
        nonlocal dom_key_rejections
        if reject or has_nonstring_key(expected):
            error = check_rejection(runners[fmt], fmt, "__dom__", payload,
                                    code=None if reject else "type mismatch")
            if not reject and error is None:
                dom_key_rejections += 1
        else:
            error = check_roundtrip(runners[fmt], fmt, "__dom__", payload, expected)
        dom_stats[fmt][int(error is not None)] += 1
        if error is not None:
            failures.append(f"[{fmt}] {cid} DOM: {error}")

    for case in cases:
        cid = case["id"]
        suite = case["suite"]
        schema = case["schema"]
        raw_data = case["data"]
        req = required_capabilities(schema, raw_data, is_root=True)
        input_value = materialize_py(schema, raw_data)
        expected = materialize_py(schema, case.get("typed_expected", raw_data))

        for fmt in FORMATS:
            missing = req - CODEC_PROFILES[fmt].capabilities()
            if missing:
                stats[suite][fmt][1] += 1
                totals[fmt][1] += 1
                continue

            encoded_in = (path / cid / f"input.{fmt}").read_bytes()
            check_dom(fmt, cid, encoded_in, input_value)
            validation = subprocess.run(
                [runners[fmt], fmt, "__validate__"], input=encoded_in, capture_output=True
            )
            if validation.returncode:
                failures.append(f"[{fmt}] {cid}: wire validator rejected valid input: {validation.stderr!r}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            error = check_roundtrip(runners[fmt], fmt, cid, encoded_in, expected)
            if error is not None:
                failures.append(f"[{fmt}] {cid} schema: {error}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            stats[suite][fmt][0] += 1
            totals[fmt][0] += 1

    # Layer 2: Schema-level invalid cases (must be rejected by generated struct across all 7 formats)
    schema_inv_pass = {fmt: 0 for fmt in FORMATS}
    schema_inv_fail = {fmt: 0 for fmt in FORMATS}
    for inv in doc["schema-invalid"]:
        iid = inv["id"]
        for fmt in FORMATS:
            encoded_in = (path / iid / f"input.{fmt}").read_bytes()
            # A malformed wire input could otherwise pass a schema rejection test.
            diff = semantic_equal(inv["data"], ref_decode(fmt, encoded_in))
            if diff is not None:
                failures.append(f"[{fmt}] {iid}: wrong schema-invalid fixture: {diff}")
                schema_inv_fail[fmt] += 1
                continue
            check_dom(fmt, iid, encoded_in, inv["data"])
            error = check_rejection(runners[fmt], fmt, iid, encoded_in, code=inv.get("error"))
            if error is not None:
                failures.append(f"[{fmt}] {iid}: {error}")
                schema_inv_fail[fmt] += 1
            else:
                schema_inv_pass[fmt] += 1

    # Layer 3: Wire/syntax-level invalid cases (must be rejected by DOM-free __validate__)
    wire_inv_pass = {fmt: 0 for fmt in FORMATS}
    wire_inv_fail = {fmt: 0 for fmt in FORMATS}
    for inv in doc["wire-invalid"]:
        iid = inv["id"]
        fmt = inv["format"]
        raw = (path / iid / f"input.{fmt}").read_bytes()
        check_dom(fmt, iid, raw, None, reject=True)
        error = check_rejection(runners[fmt], fmt, iid, raw)
        if error is not None:
            failures.append(f"[{fmt}] {iid}: {error}")
            wire_inv_fail[fmt] += 1
        else:
            wire_inv_pass[fmt] += 1

    # Print Markdown matrix summary
    suites_ordered = list(dict.fromkeys(c["suite"] for c in cases))
    header = "| Suite | " + " | ".join(FORMATS) + " |"
    sep = "| --- | " + " | ".join("---" for _ in FORMATS) + " |"
    print(header)
    print(sep)
    for suite in suites_ordered:
        cells = []
        for fmt in FORMATS:
            p, s, f = stats[suite][fmt]
            cell = f"{p}/{p + f}"
            if s:
                cell += f" ({s} skip)"
            if f:
                cell += f" **{f} FAIL**"
            cells.append(cell)
        print(f"| {suite} | " + " | ".join(cells) + " |")
    total_cells = []
    for fmt in FORMATS:
        p, s, f = totals[fmt]
        cell = f"**{p}/{p + f}**"
        if s:
            cell += f" ({s} skip)"
        if f:
            cell += f" **{f} FAIL**"
        total_cells.append(cell)
    print("| **Valid Total** | " + " | ".join(total_cells) + " |")
    sinv_cells = [
        f"{schema_inv_pass[fmt]}/{schema_inv_pass[fmt] + schema_inv_fail[fmt]}"
        + (f" **{schema_inv_fail[fmt]} FAIL**" if schema_inv_fail[fmt] else "")
        for fmt in FORMATS
    ]
    print("| **Schema Invalid** | " + " | ".join(sinv_cells) + " |")
    winv_cells = [
        f"{wire_inv_pass[fmt]}/{wire_inv_pass[fmt] + wire_inv_fail[fmt]}"
        + (f" **{wire_inv_fail[fmt]} FAIL**" if wire_inv_fail[fmt] else "")
        for fmt in FORMATS
    ]
    print("| **Wire Invalid** | " + " | ".join(winv_cells) + " |")

    print("| **DOM (all inputs)** | " + " | ".join(
        f"{passed}/{passed + failed}" for passed, failed in dom_stats.values()
    ) + " |")

    if failures:
        print("\nFailures:", file=sys.stderr)
        for line in failures:
            print("  -", line, file=sys.stderr)
        return 1

    total_passed = sum(totals[fmt][0] for fmt in FORMATS)
    total_skipped = sum(totals[fmt][1] for fmt in FORMATS)
    total_sinv = sum(schema_inv_pass.values())
    total_winv = sum(wire_inv_pass.values())
    print(
        f"\nMatrix OK: {total_passed} valid Read->Write round-trips passed "
        f"({total_skipped} spec-skipped), {total_sinv} schema-invalid rejected, "
        f"{total_winv} wire-invalid rejected. DOM: {sum(p for p, _ in dom_stats.values())} passed "
        f"(including {dom_key_rejections} non-string key rejections), 0 failed."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
