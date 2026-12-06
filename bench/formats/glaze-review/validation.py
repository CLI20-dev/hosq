"""Behavior of the actual timed APIs; this is not a conformance test suite."""
import struct
import subprocess
import sys
from pathlib import Path
from fixtures import FORMATS, encode, generate


def duplicate(doc, fmt):
    if fmt in ("cbor", "msgpack"):
        initial = encode(doc, fmt)
        assert initial[0] == 0xa2 if fmt == "cbor" else initial[0] == 0x82
        extra = encode({"version": "changed"}, fmt)
        return bytes([initial[0] + 1]) + initial[1:] + extra[1:]
    if fmt == "bson":
        initial = encode(doc, fmt)
        extra = encode({"version": "changed"}, fmt)
        contents = initial[4:-1] + extra[4:]
        return struct.pack("<i", len(contents) + 4) + contents
    raw = encode(doc, fmt)
    if fmt == "json":
        return b'{"version":"changed",' + raw[1:]
    if fmt == "toml":
        return b'version = "changed"\n' + raw
    return raw + b'version: changed\n'


def run(exe, out):
    out.mkdir(parents=True, exist_ok=True)
    print("format,case,bytes,hosq_ok,hosq_code,hosq_offset,glaze_api_ok,glaze_code,glaze_count,glaze_timed_policy_ok")
    doc = generate("legacy", 2)
    marker = b"region-1"
    for fmt in FORMATS:
        raw = encode(doc, fmt)
        assert marker in raw
        too_large = generate("legacy", 2)
        too_large["rows"][1]["readings"] = [2**31]
        missing = generate("legacy", 2)
        del missing["rows"][1]["enabled"]
        unknown = generate("legacy", 2)
        unknown["rows"][1]["unknown"] = 1
        probes = {
            "valid": raw,
            "truncated": raw[:len(raw) // 2],
            "duplicate_root_key": duplicate(doc, fmt),
            "trailing_garbage": raw + b" ?",
            "invalid_utf8_in_value": raw.replace(marker, b"\xff" + marker[1:], 1),
            "int32_overflow": encode(too_large, fmt),
            "missing_field": encode(missing, fmt),
            "unknown_field": encode(unknown, fmt),
        }
        if fmt in ("msgpack", "cbor"):
            positive_1 = b"\x01"
            longer_1 = b"\xcc\x01" if fmt == "msgpack" else b"\x18\x01"
            # Unique sentinel key/value byte sequence: id=1 has a one-byte
            # integer in both formats. Keep every other byte unchanged.
            key = b"\xa2id" if fmt == "msgpack" else b"\x62id"
            assert raw.count(key + positive_1) == 1
            probes["alternate_valid_integer_width"] = raw.replace(
                key + positive_1, key + longer_1, 1)
        for case, wire in probes.items():
            f = out / f"{case}.{fmt}"
            f.write_bytes(wire)
            r = subprocess.run([str(exe), "--probe", fmt, str(f)],
                               check=True, text=True, capture_output=True)
            print(f"{fmt},{case},{len(wire)},{r.stdout.strip()}")


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
