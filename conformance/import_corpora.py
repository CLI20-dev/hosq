#!/usr/bin/env python3
"""Import real test cases from pinned external conformance corpora into conformance/matrix/cases.json.

Records exact repository URLs and commit revisions under top-level "sources" so the
committed matrix stays 100% reproducible offline and inside Nix sandboxes.
"""

from __future__ import annotations

import json
import math
import os
import pathlib
import re
import sys
import tomllib
from typing import Any

import bson
import cbor2
import msgpack
import yaml

I64_MIN = -(1 << 63)
I64_MAX = (1 << 63) - 1
U64_MAX = (1 << 64) - 1


def sanitize_id(s: str) -> str:
    s = re.sub(r"[^a-zA-Z0-9]+", "_", s).strip("_").lower()
    if not s or s[0].isdigit():
        s = "c_" + s
    return s[:64]


def infer_schema_and_data(value: Any, depth: int = 0) -> tuple[dict[str, Any], Any] | None:
    """Infer a 1:1 hosq::types schema and canonical JSON data from a Python value."""
    if depth > 6:
        return None
    if value is None:
        return {"type": "null"}, None
    if isinstance(value, bool):
        return {"type": "bool"}, value
    if isinstance(value, int):
        if I64_MIN <= value <= I64_MAX:
            return {"type": "int64"}, value
        if 0 <= value <= U64_MAX:
            return {"type": "uint64"}, value
        return None  # bignum > 64-bit
    if isinstance(value, float):
        if math.isnan(value):
            return None  # NaN != NaN requires special handling; skip auto-import
        if math.isinf(value):
            return {"type": "float64"}, {"$float": "inf" if value > 0 else "-inf"}
        return {"type": "float64"}, value
    if isinstance(value, (bytes, bytearray)):
        if len(value) > 256:
            return None
        return {"type": "bytes"}, {"$bytes": bytes(value).hex()}
    if isinstance(value, str):
        if len(value) > 512:
            return None
        # Reject lone surrogates (invalid UTF-8)
        try:
            value.encode("utf-8", errors="strict")
        except UnicodeEncodeError:
            return None
        return {"type": "string"}, value
    if isinstance(value, list):
        if len(value) > 24:
            return None
        if not value:
            return {"type": "array", "elem": {"type": "int64"}}, []
        inferred = [infer_schema_and_data(x, depth + 1) for x in value]
        if any(r is None for r in inferred):
            return None
        schemas = [r[0] for r in inferred]  # type: ignore[index]
        datas = [r[1] for r in inferred]    # type: ignore[index]
        first_s = schemas[0]
        if all(s == first_s for s in schemas):
            return {"type": "array", "elem": first_s}, datas
        # Heterogeneous list -> std::tuple (only if <= 8 elements to keep compile fast)
        if len(schemas) <= 8:
            return {"type": "tuple", "elems": schemas}, datas
        return None
    if isinstance(value, dict):
        if len(value) > 16:
            return None
        if not value:
            return {
                "type": "mapping",
                "key": {"type": "string"},
                "value": {"type": "int64"},
            }, {}
        if all(isinstance(k, str) for k in value.keys()):
            fields = []
            out_obj: dict[str, Any] = {}
            for k, v in value.items():
                try:
                    k.encode("utf-8", errors="strict")
                except UnicodeEncodeError:
                    return None
                if "\x00" in k or len(k) > 64:
                    return None
                res = infer_schema_and_data(v, depth + 1)
                if res is None:
                    return None
                f_schema, f_data = res
                fields.append({"key": k, "schema": f_schema})
                out_obj[k] = f_data
            return {"type": "object", "fields": fields}, out_obj
        # Non-string keyed map (e.g. int64 -> T)
        k_inferred = [infer_schema_and_data(k, depth + 1) for k in value.keys()]
        v_inferred = [infer_schema_and_data(v, depth + 1) for v in value.values()]
        if any(r is None for r in k_inferred) or any(r is None for r in v_inferred):
            return None
        k_schemas = [r[0] for r in k_inferred]  # type: ignore[index]
        v_schemas = [r[0] for r in v_inferred]  # type: ignore[index]
        if (
            k_schemas[0]["type"] in ("int64", "uint64", "string")
            and all(s == k_schemas[0] for s in k_schemas)
            and all(s == v_schemas[0] for s in v_schemas)
        ):
            pairs = [
                [k_inferred[i][1], v_inferred[i][1]]  # type: ignore[index]
                for i in range(len(value))
            ]
            return {
                "type": "mapping",
                "key": k_schemas[0],
                "value": v_schemas[0],
            }, pairs
        return None
    return None


def schema_signature(schema: dict[str, Any]) -> str:
    kind = schema["type"]
    if kind == "array":
        return f"arr({schema_signature(schema['elem'])})"
    if kind == "tuple":
        return "tup(" + ",".join(schema_signature(e) for e in schema["elems"]) + ")"
    if kind == "mapping":
        return f"map({schema_signature(schema['key'])},{schema_signature(schema['value'])})"
    if kind == "object":
        return "obj(" + ",".join(sorted(schema_signature(f["schema"]) for f in schema["fields"])) + ")"
    return kind


def import_json_suite(repo_dir: pathlib.Path, max_cases: int = 10) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    valid_cases: list[dict[str, Any]] = []
    wire_invalid: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    test_dir = repo_dir / "test_parsing"
    for p in sorted(test_dir.glob("y_*.json")):
        if len(valid_cases) >= max_cases:
            break
        try:
            val = json.loads(p.read_bytes().decode("utf-8"))
        except Exception:
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs and len(valid_cases) >= 4:
            continue
        seen_sigs.add(sig)
        valid_cases.append(
            {
                "id": sanitize_id(f"imp_json_{p.stem}"),
                "suite": "json-suite",
                "source_file": f"test_parsing/{p.name}",
                "description": f"Imported from nst/JSONTestSuite ({p.name})",
                "schema": schema,
                "data": data,
            }
        )
    # Pick representative n_*.json wire-invalid cases
    n_targets = [
        "n_array_1_true_without_comma.json",
        "n_array_unclosed.json",
        "n_number_0.1.2.json",
        "n_object_trailing_comma.json",
        "n_object_unquoted_key.json",
        "n_string_1_surrogate_then_escape.json",
        "n_string_unescaped_newline.json",
        "n_structure_trailing_#.json",
    ]
    for name in n_targets:
        p = test_dir / name
        if p.exists():
            wire_invalid.append(
                {
                    "id": sanitize_id(f"wire_json_{p.stem}"),
                    "format": "json",
                    "source_file": f"test_parsing/{p.name}",
                    "hex": p.read_bytes().hex(),
                }
            )
    return valid_cases, wire_invalid


def import_toml_suite(repo_dir: pathlib.Path, max_cases: int = 8) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    valid_cases: list[dict[str, Any]] = []
    wire_invalid: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    valid_dir = repo_dir / "tests" / "valid"
    for p in sorted(valid_dir.rglob("*.toml")):
        if len(valid_cases) >= max_cases:
            break
        try:
            val = tomllib.loads(p.read_bytes().decode("utf-8"))
        except Exception:
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs:
            continue
        seen_sigs.add(sig)
        rel = p.relative_to(repo_dir).as_posix()
        valid_cases.append(
            {
                "id": sanitize_id(f"imp_toml_{p.parent.name}_{p.stem}"),
                "suite": "toml-suite",
                "source_file": rel,
                "description": f"Imported from toml-lang/toml-test ({rel})",
                "schema": schema,
                "data": data,
            }
        )
    inv_dir = repo_dir / "tests" / "invalid"
    for p in sorted(inv_dir.rglob("*.toml"))[:8]:
        rel = p.relative_to(repo_dir).as_posix()
        wire_invalid.append(
            {
                "id": sanitize_id(f"wire_toml_{p.parent.name}_{p.stem}"),
                "format": "toml",
                "source_file": rel,
                "hex": p.read_bytes().hex(),
            }
        )
    return valid_cases, wire_invalid


def import_cbor_suite(repo_dir: pathlib.Path, max_cases: int = 8) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    vec_file = repo_dir / "appendix_a.json"
    entries = json.loads(vec_file.read_text(encoding="utf-8"))
    for idx, entry in enumerate(entries):
        if len(valid_cases) >= max_cases:
            break
        try:
            raw = bytes.fromhex(entry["hex"])
            val = cbor2.loads(raw)
        except Exception:
            continue
        # Only import structured containers or interesting uint64/bytes
        if not isinstance(val, (dict, list, bytes)):
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs:
            continue
        seen_sigs.add(sig)
        valid_cases.append(
            {
                "id": f"imp_cbor_vec_{idx}",
                "suite": "cbor-suite",
                "source_file": f"appendix_a.json[{idx}]",
                "description": f"Imported from cbor/test-vectors appendix_a.json[{idx}]",
                "schema": schema,
                "data": data,
            }
        )
    return valid_cases


def import_msgpack_suite(repo_dir: pathlib.Path, max_cases: int = 8) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    src_dir = repo_dir / "src"
    for p in sorted(src_dir.glob("*.yaml")):
        if len(valid_cases) >= max_cases:
            break
        try:
            entries = yaml.safe_load(p.read_text(encoding="utf-8"))
        except Exception:
            continue
        if not isinstance(entries, list):
            continue
        for idx, entry in enumerate(entries):
            if len(valid_cases) >= max_cases:
                break
            if not isinstance(entry, dict) or "msgpack" not in entry:
                continue
            hex_list = entry["msgpack"]
            if not hex_list:
                continue
            try:
                raw = bytes.fromhex(hex_list[0].replace("-", ""))
                val = msgpack.unpackb(raw, strict_map_key=False)
            except Exception:
                continue
            if not isinstance(val, (dict, list, bytes)):
                continue
            res = infer_schema_and_data(val)
            if res is None:
                continue
            schema, data = res
            sig = schema_signature(schema)
            if sig in seen_sigs:
                continue
            seen_sigs.add(sig)
            valid_cases.append(
                {
                    "id": sanitize_id(f"imp_msgpack_{p.stem}_{idx}"),
                    "suite": "msgpack-suite",
                    "source_file": f"src/{p.name}[{idx}]",
                    "description": f"Imported from kawanet/msgpack-test-suite ({p.name}[{idx}])",
                    "schema": schema,
                    "data": data,
                }
            )
    return valid_cases


def import_bson_suite(repo_dir: pathlib.Path, max_cases: int = 8) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    valid_cases: list[dict[str, Any]] = []
    wire_invalid: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    test_dir = repo_dir / "source" / "bson-corpus" / "tests"
    target_files = ["document.json", "array.json", "boolean.json", "int64.json", "double.json", "string.json", "null.json", "binary.json"]
    for fname in target_files:
        p = test_dir / fname
        if not p.exists():
            continue
        doc = json.loads(p.read_text(encoding="utf-8"))
        for idx, v in enumerate(doc.get("valid", [])):
            if len(valid_cases) >= max_cases:
                break
            cbson = v.get("canonical_bson")
            if not cbson:
                continue
            try:
                val = bson.decode(bytes.fromhex(cbson))
            except Exception:
                continue
            res = infer_schema_and_data(val)
            if res is None:
                continue
            schema, data = res
            sig = schema_signature(schema)
            if sig in seen_sigs:
                continue
            seen_sigs.add(sig)
            valid_cases.append(
                {
                    "id": sanitize_id(f"imp_bson_{p.stem}_{idx}"),
                    "suite": "bson-suite",
                    "source_file": f"source/bson-corpus/tests/{fname}[valid:{idx}]",
                    "description": f"Imported from mongodb/specifications ({fname}: {v.get('description', '')})",
                    "schema": schema,
                    "data": data,
                }
            )
        for idx, d in enumerate(doc.get("decodeErrors", [])):
            if len(wire_invalid) >= 8:
                break
            bhex = d.get("bson")
            if bhex:
                wire_invalid.append(
                    {
                        "id": sanitize_id(f"wire_bson_{p.stem}_{idx}"),
                        "format": "bson",
                        "source_file": f"source/bson-corpus/tests/{fname}[decodeErrors:{idx}]",
                        "hex": bhex.lower(),
                    }
                )
    return valid_cases, wire_invalid


def import_yaml_suite(repo_dir: pathlib.Path, max_cases: int = 8) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    for case_dir in sorted(repo_dir.iterdir()):
        if len(valid_cases) >= max_cases:
            break
        if not case_dir.is_dir() or (case_dir / "error").exists():
            continue
        in_json = case_dir / "in.json"
        if not in_json.exists():
            continue
        try:
            val = json.loads(in_json.read_text(encoding="utf-8"))
        except Exception:
            continue
        if not isinstance(val, (dict, list)):
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs:
            continue
        seen_sigs.add(sig)
        valid_cases.append(
            {
                "id": sanitize_id(f"imp_yaml_{case_dir.name}"),
                "suite": "yaml-suite",
                "source_file": f"{case_dir.name}/in.json",
                "description": f"Imported from yaml/yaml-test-suite ({case_dir.name})",
                "schema": schema,
                "data": data,
            }
        )
    return valid_cases


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent
    cases_path = root / "matrix" / "cases.json"
    existing = json.loads(cases_path.read_text(encoding="utf-8"))

    # Keep handcrafted cases (non-imp_* IDs)
    handcrafted = [c for c in existing["cases"] if not c["id"].startswith("imp_")]

    corpora_tmp = pathlib.Path(os.environ.get("HOSQ_IMPORT_TMP", "/tmp/hosq_corpora"))
    toml_dir = pathlib.Path(os.environ["HOSQ_TOML_CORPUS"])
    cbor_dir = pathlib.Path(os.environ["HOSQ_CBOR_CORPUS"])
    yaml_dir = pathlib.Path(os.environ["HOSQ_YAML_CORPUS"])
    json_dir = corpora_tmp / "JSONTestSuite"
    msgpack_dir = corpora_tmp / "msgpack-test-suite"
    bson_dir = corpora_tmp / "mongodb-specs"

    json_valid, json_inv = import_json_suite(json_dir)
    toml_valid, toml_inv = import_toml_suite(toml_dir)
    cbor_valid = import_cbor_suite(cbor_dir)
    msgpack_valid = import_msgpack_suite(msgpack_dir)
    bson_valid, bson_inv = import_bson_suite(bson_dir)
    yaml_valid = import_yaml_suite(yaml_dir)

    extra_wire_invalid = [
        {"id": "wire_cbor_truncated_array", "format": "cbor", "source_file": "handcrafted", "hex": "8201"},
        {"id": "wire_cbor_truncated_string", "format": "cbor", "source_file": "handcrafted", "hex": "656162"},
        {"id": "wire_cbor_trailing_byte", "format": "cbor", "source_file": "handcrafted", "hex": "0102"},
        {"id": "wire_msgpack_truncated_map", "format": "msgpack", "source_file": "handcrafted", "hex": "81a161"},
        {"id": "wire_msgpack_never_used_c1", "format": "msgpack", "source_file": "handcrafted", "hex": "c1"},
        {"id": "wire_msgpack_trailing_byte", "format": "msgpack", "source_file": "handcrafted", "hex": "0102"},
        {"id": "wire_flexbuffers_empty", "format": "flexbuffers", "source_file": "handcrafted", "hex": ""},
        {"id": "wire_flexbuffers_truncated", "format": "flexbuffers", "source_file": "handcrafted", "hex": "0001"},
        {"id": "wire_yaml_unterminated_quote", "format": "yaml", "source_file": "handcrafted", "hex": b'a: "unterminated\n'.hex()},
        {"id": "wire_yaml_unterminated_flow", "format": "yaml", "source_file": "handcrafted", "hex": b"[1, 2\n".hex()},
    ]

    schema_invalid_cases = [
        {
            "id": "schema_inv_string_for_int",
            "target_case": "core_flat_primitives",
            "description": "String supplied where Int64 is declared",
            "data": {
                "name": "ok",
                "signed_val": "not-an-int",
                "unsigned_val": 1,
                "ratio": 1.0,
                "active": True,
            },
        },
        {
            "id": "schema_inv_float_for_int",
            "target_case": "core_flat_primitives",
            "description": "Fractional float supplied where Int64 is declared",
            "data": {
                "name": "ok",
                "signed_val": 1.5,
                "unsigned_val": 1,
                "ratio": 1.0,
                "active": True,
            },
        },
        {
            "id": "schema_inv_int_for_bool",
            "target_case": "core_flat_primitives",
            "description": "Integer 1 supplied where Bool is declared",
            "data": {
                "name": "ok",
                "signed_val": 1,
                "unsigned_val": 1,
                "ratio": 1.0,
                "active": 1,
            },
        },
        {
            "id": "schema_inv_negative_for_uint64",
            "target_case": "core_flat_primitives",
            "description": "Negative integer supplied where Uint64 is declared",
            "data": {
                "name": "ok",
                "signed_val": 1,
                "unsigned_val": -1,
                "ratio": 1.0,
                "active": True,
            },
        },
        {
            "id": "schema_inv_unknown_member",
            "target_case": "core_flat_primitives",
            "description": "Undeclared extra member rejected by strict schema",
            "data": {
                "name": "ok",
                "signed_val": 1,
                "unsigned_val": 1,
                "ratio": 1.0,
                "active": True,
                "unexpected": 999,
            },
        },
        {
            "id": "schema_inv_duplicate_canonical_and_alias",
            "target_case": "core_field_aliases",
            "description": "Both canonical key 'id' and alias 'i' supplied in same object",
            "data": {
                "id": 1,
                "i": 2,
                "name": "dup",
            },
        },
    ]

    all_cases = (
        handcrafted
        + json_valid
        + toml_valid
        + cbor_valid
        + msgpack_valid
        + bson_valid
        + yaml_valid
    )

    out_doc = {
        "version": 2,
        "sources": {
            "nst/JSONTestSuite": {
                "url": "https://github.com/nst/JSONTestSuite",
                "rev": "1ef36fa01286573e846ac449e8683f8833c5b26a",
            },
            "toml-lang/toml-test": {
                "url": "https://github.com/toml-lang/toml-test",
                "rev": "ff49d109861c1ad25af53f687f2aef19ab650600",
            },
            "cbor/test-vectors": {
                "url": "https://github.com/cbor/test-vectors",
                "rev": "aba89b653e484bc8573c22f3ff35641d79dfd8c1",
            },
            "yaml/yaml-test-suite": {
                "url": "https://github.com/yaml/yaml-test-suite",
                "rev": "6ad3d2c62885d82fc349026c136ef560838fdf3d",
            },
            "kawanet/msgpack-test-suite": {
                "url": "https://github.com/kawanet/msgpack-test-suite",
                "rev": "e04f6edeaae589c768d6b70fcce80aa786b7800e",
            },
            "mongodb/specifications": {
                "url": "https://github.com/mongodb/specifications",
                "rev": "4597fe9d19640643419df4c216403787a31f81e4",
            },
        },
        "cases": all_cases,
        "schema_invalid_cases": schema_invalid_cases,
        "wire_invalid_cases": json_inv + toml_inv + bson_inv + extra_wire_invalid,
    }

    cases_path.write_text(json.dumps(out_doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(
        f"Imported {len(all_cases)} valid cases "
        f"(+{len(all_cases) - len(handcrafted)} from external suites), "
        f"{len(schema_invalid_cases)} schema-invalid cases, "
        f"{len(out_doc['wire_invalid_cases'])} wire-invalid cases."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
