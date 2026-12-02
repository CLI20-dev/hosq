#!/usr/bin/env python3
"""Run schema-driven Read -> Validate -> Write -> Validate matrix across all 7 formats."""

from __future__ import annotations

import json
import math
import pathlib
import subprocess
import sys
import tomllib
from collections import defaultdict
from typing import Any

import bson
import cbor2
import flatbuffers.flexbuffers as flexbuffers
import msgpack
import yaml

FORMATS = ["json", "toml", "msgpack", "bson", "cbor", "flexbuffers", "yaml"]

# Spec-level format incompatibilities (explicitly skipped and reported in matrix).
UNSUPPORTED_CAPABILITIES: dict[str, set[str]] = {
    "json": {"has_bytes", "has_non_string_key", "has_non_finite_float"},
    "toml": {
        "has_null",
        "has_bytes",
        "has_uint64_above_i64",
        "has_non_string_key",
        "has_root_non_object",
    },
    "msgpack": set(),
    "bson": {
        "has_uint64_above_i64",
        "has_non_string_key",
        "has_root_non_object",
    },
    "cbor": set(),
    "flexbuffers": {
        "has_non_string_key",
        "has_non_ascii_key",     # Python flatbuffers.flexbuffers encodes keys as ASCII
        "has_uint64_above_i64",  # Python flatbuffers.flexbuffers rejects uint64 > INT64_MAX
    },
    "yaml": {"has_bytes"},  # YAML 1.2 core schema has no native binary tag yet
}

I64_MAX = (1 << 63) - 1


def detect_capabilities(schema: dict[str, Any], data: Any, is_root: bool = True) -> set[str]:
    caps: set[str] = set()
    kind = schema["type"]
    if is_root and kind != "object":
        caps.add("has_root_non_object")
    if kind == "null":
        caps.add("has_null")
    elif kind == "bytes":
        caps.add("has_bytes")
    elif kind == "uint64":
        if isinstance(data, int) and not isinstance(data, bool) and data > I64_MAX:
            caps.add("has_uint64_above_i64")
    elif kind == "float64":
        if isinstance(data, dict) and "$float" in data:
            caps.add("has_non_finite_float")
    elif kind == "array":
        for item in data:
            caps |= detect_capabilities(schema["elem"], item, is_root=False)
    elif kind == "object":
        for field in schema["fields"]:
            k = field["key"]
            if not k.isascii():
                caps.add("has_non_ascii_key")
            if k in data:
                caps |= detect_capabilities(field["schema"], data[k], is_root=False)
    elif kind == "mapping":
        if schema["key"]["type"] != "string":
            caps.add("has_non_string_key")
        if isinstance(data, dict):
            for k, v in data.items():
                caps |= detect_capabilities(schema["key"], k, is_root=False)
                caps |= detect_capabilities(schema["value"], v, is_root=False)
        else:
            for k, v in data:
                caps |= detect_capabilities(schema["key"], k, is_root=False)
                caps |= detect_capabilities(schema["value"], v, is_root=False)
    return caps


def materialize_py(schema: dict[str, Any], data: Any) -> Any:
    """Convert canonical JSON case data into native Python values (bytes, inf, dicts)."""
    kind = schema["type"]
    if kind == "bytes":
        return bytes.fromhex(data["$bytes"])
    if kind == "float64":
        if isinstance(data, dict) and "$float" in data:
            return float(data["$float"])
        return float(data)
    if kind == "array":
        return [materialize_py(schema["elem"], x) for x in data]
    if kind == "object":
        return {
            f["key"]: materialize_py(f["schema"], data[f["key"]])
            for f in schema["fields"]
            if f["key"] in data
        }
    if kind == "mapping":
        if isinstance(data, dict):
            return {
                materialize_py(schema["key"], k): materialize_py(schema["value"], v)
                for k, v in data.items()
            }
        return {
            materialize_py(schema["key"], k): materialize_py(schema["value"], v)
            for k, v in data
        }
    return data


def toml_escape_str(s: str) -> str:
    out = ['"']
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 0x20:
            out.append(f"\\u{ord(ch):04x}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def toml_value(v: Any) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, float):
        if math.isnan(v):
            return "nan"
        if math.isinf(v):
            return "inf" if v > 0 else "-inf"
        s = repr(v)
        if "." not in s and "e" not in s and "E" not in s:
            s += ".0"
        return s
    if isinstance(v, str):
        return toml_escape_str(v)
    if isinstance(v, list):
        return "[" + ", ".join(toml_value(x) for x in v) + "]"
    if isinstance(v, dict):
        items = ", ".join(f"{toml_escape_str(k)} = {toml_value(val)}" for k, val in v.items())
        return "{" + items + "}"
    raise TypeError(f"Unsupported TOML value: {type(v)}")


def encode_toml(obj: dict[str, Any]) -> bytes:
    lines = [f"{toml_escape_str(k)} = {toml_value(v)}" for k, v in obj.items()]
    return ("\n".join(lines) + "\n").encode("utf-8")


def ref_encode(fmt: str, value: Any) -> bytes:
    if fmt == "json":
        return json.dumps(value, ensure_ascii=False, allow_nan=False).encode("utf-8")
    if fmt == "toml":
        return encode_toml(value)
    if fmt == "msgpack":
        return msgpack.packb(value, use_bin_type=True)
    if fmt == "bson":
        return bson.encode(value)
    if fmt == "cbor":
        return cbor2.dumps(value)
    if fmt == "flexbuffers":
        return bytes(flexbuffers.Dumps(value))
    if fmt == "yaml":
        return yaml.safe_dump(value, allow_unicode=True, sort_keys=False).encode("utf-8")
    raise ValueError(f"Unknown format: {fmt}")


def ref_decode(fmt: str, raw: bytes) -> Any:
    if fmt == "json":
        return json.loads(raw.decode("utf-8"))
    if fmt == "toml":
        return tomllib.loads(raw.decode("utf-8"))
    if fmt == "msgpack":
        return msgpack.unpackb(raw, strict_map_key=False)
    if fmt == "bson":
        return bson.decode(raw)
    if fmt == "cbor":
        return cbor2.loads(raw)
    if fmt == "flexbuffers":
        return flexbuffers.Loads(raw)
    if fmt == "yaml":
        return yaml.safe_load(raw.decode("utf-8"))
    raise ValueError(f"Unknown format: {fmt}")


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


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: check_matrix.py <matrix_runner_bin> [cases.json]", file=sys.stderr)
        return 1

    runner_bin = sys.argv[1]
    root = pathlib.Path(__file__).resolve().parent
    cases_path = pathlib.Path(sys.argv[2]) if len(sys.argv) >= 3 else root / "matrix" / "cases.json"
    doc = json.loads(cases_path.read_text(encoding="utf-8"))
    cases = doc["cases"]

    # stats[suite][fmt] = [passed, skipped, failed]
    stats: dict[str, dict[str, list[int]]] = defaultdict(
        lambda: {fmt: [0, 0, 0] for fmt in FORMATS}
    )
    totals: dict[str, list[int]] = {fmt: [0, 0, 0] for fmt in FORMATS}
    failures: list[str] = []

    for case in cases:
        cid = case["id"]
        suite = case["suite"]
        schema = case["schema"]
        raw_data = case["data"]
        caps = detect_capabilities(schema, raw_data, is_root=True)
        expected = materialize_py(schema, raw_data)

        for fmt in FORMATS:
            blocked = caps & UNSUPPORTED_CAPABILITIES[fmt]
            if blocked:
                stats[suite][fmt][1] += 1
                totals[fmt][1] += 1
                continue

            try:
                encoded_in = ref_encode(fmt, expected)
            except Exception as exc:
                failures.append(f"[{fmt}] {cid}: reference encode failed: {exc}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            proc = subprocess.run(
                [runner_bin, fmt, cid],
                input=encoded_in,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
            )
            if proc.returncode != 0:
                err_txt = proc.stderr.decode("utf-8", errors="replace").strip()
                failures.append(f"[{fmt}] {cid}: hosq runner failed (rc={proc.returncode}): {err_txt}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            try:
                decoded_out = ref_decode(fmt, proc.stdout)
            except Exception as exc:
                failures.append(f"[{fmt}] {cid}: reference decode of hosq output failed: {exc}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            diff = semantic_equal(expected, decoded_out)
            if diff is not None:
                failures.append(f"[{fmt}] {cid}: mismatch after Read->Write round-trip: {diff}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            stats[suite][fmt][0] += 1
            totals[fmt][0] += 1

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
    print("| **Total** | " + " | ".join(total_cells) + " |")

    if failures:
        print("\nFailures:", file=sys.stderr)
        for line in failures:
            print("  -", line, file=sys.stderr)
        return 1

    total_passed = sum(totals[fmt][0] for fmt in FORMATS)
    total_skipped = sum(totals[fmt][1] for fmt in FORMATS)
    print(f"\nMatrix OK: {total_passed} Read->Write struct round-trips passed, {total_skipped} spec-skipped, 0 failed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
