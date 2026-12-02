"""Validate the BSON wire inputs in the MongoDB BSON corpus."""

import base64
from collections import Counter
import json
from pathlib import Path
import subprocess
import sys

import bson
from bson import json_util
from bson.decimal128 import Decimal128


# MongoDB permits these encodings. HOSQ requires sequential array indices
# and alphabetically ordered regex flags.
STRICT_REJECTIONS = {
    ("array.json", "Single Element Array with index set incorrectly to empty string"),
    ("array.json", "Single Element Array with index set incorrectly to ab"),
    ("array.json", "Multi Element Array with duplicate indexes"),
    ("regex.json", "flags not alphabetized"),
}


def opaque_extjson(marker, raw):
    if marker in (0x06, 0x7f, 0xff):
        assert not raw
        return {0x06: {"$undefined": True}, 0x7f: {"$maxKey": 1}, 0xff: {"$minKey": 1}}[marker]
    if marker in (0x0d, 0x0e):
        return {"$code" if marker == 0x0d else "$symbol": raw.decode()}
    if marker == 0x0b:
        pattern, options, end = raw.split(b"\0")
        assert not end
        return {"$regularExpression": {"pattern": pattern.decode(), "options": options.decode()}}
    if marker == 0x0c:
        size = int.from_bytes(raw[:4], "little")
        assert len(raw) == 4 + size + 12 and raw[3 + size] == 0
        return {"$dbPointer": {"$ref": raw[4:3 + size].decode(), "$id": {"$oid": raw[-12:].hex()}}}
    if marker == 0x0f:
        size = int.from_bytes(raw[4:8], "little")
        assert len(raw) == int.from_bytes(raw[:4], "little") and raw[7 + size] == 0
        scope = bson.decode(raw[8 + size:])
        return {"$code": raw[8:7 + size].decode(),
                "$scope": json.loads(json_util.dumps(scope, json_options=json_util.CANONICAL_JSON_OPTIONS))}
    raise ValueError(f"unknown BSON extension marker {marker:#x}")


def extended_json(node):
    kind = node["t"]
    value = node.get("v")
    if kind == "obj":
        return {extended_json(k): extended_json(v) for k, v in value}
    if kind == "arr":
        return [extended_json(v) for v in value]
    if kind in ("null", "str", "bool"):
        return value
    if kind in ("int32", "int64"):
        return {"$numberInt" if kind == "int32" else "$numberLong": str(value)}
    if kind == "float":
        return {"$numberDouble": str(value)}
    if kind == "instant":
        seconds, nanos = value
        if nanos % 1_000_000 or not 0 <= nanos < 1_000_000_000:
            raise ValueError(f"invalid BSON millisecond remainder: {nanos}")
        return {"$date": {"$numberLong": str(seconds * 1000 + nanos // 1_000_000)}}
    if kind == "timestamp":
        return {"$timestamp": {"t": value[0], "i": value[1]}}
    if kind == "oid":
        return {"$oid": value}
    if kind == "bytes":
        return {"$binary": {"base64": base64.b64encode(bytes.fromhex(value)).decode(),
                            "subType": f"{node['subtype']:02x}"}}
    if kind == "decimal128":
        return {"$numberDecimal": str(Decimal128.from_bid(bytes.fromhex(value)))}
    if kind == "opaque":
        return opaque_extjson(node["marker"], bytes.fromhex(value))
    raise ValueError(f"unknown probe type {kind}")


def normalize(value):
    if isinstance(value, list):
        return [normalize(item) for item in value]
    if isinstance(value, dict):
        if value.keys() == {"$numberDouble"}:
            return {"$numberDouble": float(value["$numberDouble"]).hex()}
        if value.keys() == {"$binary"}:
            binary = value["$binary"]
            return {"$binary": {**binary, "subType": f"{int(binary['subType'], 16):02x}"}}
        return {key: normalize(item) for key, item in value.items()}
    return value


def main(runner, probe, corpus):
    counts = Counter()

    def check(path, case, field, expected_status):
        raw = bytes.fromhex(case[field])
        proc = subprocess.run([runner, "bson", "__validate__"], input=raw, capture_output=True)
        if proc.returncode != expected_status:
            raise ValueError(f"{path.name}, {case['description']}, {field}: "
                             f"expected exit {expected_status}, got {proc.returncode}: {proc.stderr!r}")
        if expected_status == 0:
            golden = "converted_extjson" if field == "converted_bson" else "canonical_extjson"
            expected = json.loads(case[golden])
            decoded = subprocess.run([probe, "bson-decode"], input=raw, capture_output=True)
            if decoded.returncode:
                raise ValueError(f"{path.name}, {case['description']}, {field}: {decoded.stderr!r}")
            actual = extended_json(json.loads(decoded.stdout))
            if normalize(actual) != normalize(expected):
                raise ValueError(f"{path.name}, {case['description']}, {field}: "
                                 f"decoded {actual!r}, expected {expected!r}")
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
          f"documents matched Extended JSON, {counts['bson', 2]} decode errors and {counts['degenerate_bson', 2]} "
          f"noncanonical documents rejected; {counts['parseErrors']} text parse cases outside the wire API")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]))
