"""Decode every upstream MessagePack wire encoding, including alternatives."""

import json
from pathlib import Path
import subprocess
import sys

import msgpack


def tagged(value):
    if isinstance(value, msgpack.Timestamp):
        return {"t": "timestamp", "v": [value.seconds, value.nanoseconds]}
    if isinstance(value, msgpack.ExtType):
        return {"t": "ext", "v": [value.code, value.data.hex()]}
    if value is None:
        return {"t": "null"}
    if isinstance(value, dict):
        return {"t": "obj", "v": [[tagged(k), tagged(v)] for k, v in value.items()]}
    if isinstance(value, list):
        return {"t": "arr", "v": [tagged(v) for v in value]}
    if isinstance(value, bytes):
        return {"t": "bytes", "v": value.hex()}
    return {"t": {bool: "bool", int: "int", float: "float", str: "str"}[type(value)], "v": value}


def normalize_integer(node):
    # Python uses one integer type for signed and unsigned wire encodings.
    if node.get("t") == "uint":
        node["t"] = "int"
    return node


def main(probe, corpus):
    suite = json.loads((corpus / "dist/msgpack-test-suite.json").read_text())
    count = 0
    for group, cases in suite.items():
        for index, case in enumerate(cases):
            for wire in case["msgpack"]:
                raw = bytes.fromhex(wire.replace("-", ""))
                proc = subprocess.run([probe, "msgpack-decode"], input=raw, capture_output=True)
                expected = tagged(msgpack.unpackb(raw, strict_map_key=False))
                if proc.returncode or json.loads(proc.stdout, object_hook=normalize_integer) != expected:
                    raise ValueError(f"{group}[{index}], {wire}: expected {expected}, got {proc}")
                count += 1
    if not count:
        raise ValueError("empty MessagePack corpus")
    print(f"MessagePack corpus: {count} wire encodings matched across {len(suite)} groups")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]))
