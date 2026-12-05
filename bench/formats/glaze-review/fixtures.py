"""Independently generate and validate shared inputs; no HOSQ/Glaze writers."""
import argparse
import hashlib
import io
import json
import random
import struct
import tomllib
from pathlib import Path

import bson
import cbor2
import msgpack
import yaml

FORMATS = ("json", "bson", "cbor", "msgpack", "toml", "yaml")
PROFILES = ("legacy", "wide", "ordered", "unicode", "wide64",
            "sparse-short", "long-mixed64")
INTEGER_RANGES = ((-128, 127), (-32768, 32767), (-2**31, 2**31 - 1),
                  (-2**63, 2**63 - 1))


def generate(profile, count):
    randomizer = random.Random(91241 if profile == "legacy" else 731563)
    rows = []
    for i in range(count):
        if profile == "legacy":
            items = [(i * 31 + j * 97) % 20001 - 10000 for j in range(i % 45)]
        elif profile == "sparse-short":
            # Many empty vectors; non-empty vectors contain one to four small values.
            n = randomizer.randrange(1, 5) if i % 3 == 0 else 0
            items = [randomizer.randint(-128, 127) for _ in range(n)]
        elif profile == "long-mixed64":
            # Short rows dominate; occasional long arrays mix wire widths.
            n = randomizer.randrange(128, 385) if i % 8 == 0 else randomizer.randrange(9)
            items = [randomizer.randint(*INTEGER_RANGES[(i + j) % 4])
                     for j in range(n)]
        else:
            n = randomizer.randrange(129 if i % 37 == 0 else 45)
            lo, hi = randomizer.choice(
                [(-32, 127), (-32768, 32767), (-2**31, 2**31 - 1)]
            )
            items = [randomizer.randint(lo, hi) for _ in range(n)]
            if profile == "wide64":
                bounds = [(-32, 127), (-32768, 32767),
                          (-2**31, 2**31 - 1), (-2**63, 2**63 - 1)]
                items = [randomizer.randint(*bounds[(i + j) % 4]) for j in range(n)]
        label = f"region-{i}-sensor-{i % 17}"
        if profile == "unicode" and (i == count - 1 or i % 97 == 0):
            label += ' 残差 α "測定" \\ sample'
        fields = [
            ("id", i), ("enabled", i % 3 != 0), ("value", (i % 333) * .125),
            ("label", label), ("readings", items),
        ]
        if profile != "ordered":
            randomizer.shuffle(fields)
        rows.append(dict(fields))
    return {"rows": rows, "version": "2026-12"}


def dumps(value):
    return json.dumps(value, ensure_ascii=False, allow_nan=False)


def encode(doc, fmt, inline=False):
    rows = doc.get("rows", [])
    if fmt == "json":
        return json.dumps(doc, separators=(",", ":"), ensure_ascii=False).encode()
    if fmt == "bson":
        return bson.BSON.encode(doc)
    if fmt == "cbor":
        return cbor2.dumps(doc)
    if fmt == "msgpack":
        return msgpack.packb(doc, use_bin_type=True)
    if fmt == "toml":
        prefix = "version = " + dumps(doc["version"]) + "\n"
        if inline:
            return (
                prefix + "rows = [\n" + ",\n".join(
                    "{ " + ", ".join(f"{k} = {dumps(v)}" for k, v in r.items()) + " }"
                    for r in rows
                ) + "\n]\n"
            ).encode()
        return (
            prefix + "\n".join(
                "[[rows]]\n" + "\n".join(f"{k} = {dumps(v)}" for k, v in r.items())
                for r in rows
            ) + "\n"
        ).encode()
    return (
        "rows:\n" + "\n".join(
            "\n".join(("  - " if j == 0 else "    ") + f"{k}: {dumps(v)}"
                      for j, (k, v) in enumerate(r.items()))
            for r in rows
        ) + "\nversion: " + dumps(doc["version"]) + "\n"
    ).encode()


def cbor_typed_int_array(_decoder, tag):
    # RFC 8746 signed typed arrays used by Glaze's vector<int32/int64> writer.
    types = {74: ">i", 75: ">q", 78: "<i", 79: "<q"}
    if tag.tag not in types or not isinstance(tag.value, bytes):
        raise ValueError(f"unexpected CBOR tag {tag.tag}")
    return [value for (value,) in struct.iter_unpack(types[tag.tag], tag.value)]


def decode(raw, fmt):
    if fmt == "json":
        return json.loads(raw)
    if fmt == "bson":
        return bson.BSON(raw).decode()
    if fmt == "cbor":
        # cbor2.loads accepts a valid leading item; also verify EOS.
        f = io.BytesIO(raw)
        value = cbor2.CBORDecoder(f, tag_hook=cbor_typed_int_array).decode()
        if f.read(1):
            raise ValueError("trailing CBOR data")
        return value
    if fmt == "msgpack":
        return msgpack.unpackb(raw)
    if fmt == "toml":
        return tomllib.loads(raw.decode())
    return yaml.safe_load(raw)


def verify(value, ref):
    # Some writers spell an exactly integral double as an integer; allow
    # that only for the declared double field, never for bool, id, readings.
    assert set(value) == set(ref) and type(value["version"]) is str
    assert type(value["rows"]) is list and len(value["rows"]) == len(ref["rows"])
    assert value["version"] == ref["version"]
    for ar, er in zip(value["rows"], ref["rows"], strict=True):
        assert ar == er and isinstance(ar["id"], int) and not isinstance(ar["id"], bool) and type(ar["enabled"]) is bool
        assert type(ar["value"]) in (float, int) and type(ar["label"]) is str
        assert type(ar["readings"]) is list and all(isinstance(n, int) and not isinstance(n, bool) for n in ar["readings"])


def make(out, profiles, counts):
    print("profile,rows,shape,format,bytes,sha256,path")
    for profile in profiles:
        for n in counts:
            doc = generate(profile, n)
            directory = out / profile / str(n)
            directory.mkdir(parents=True, exist_ok=True)
            for fmt in FORMATS:
                for shape in (("default", "inline") if fmt == "toml" else ("default",)):
                    raw = encode(doc, fmt, shape == "inline")
                    verify(decode(raw, fmt), doc)
                    filename = f"{'inline' if shape == 'inline' else 'input'}.{fmt}"
                    path = directory / filename
                    path.write_bytes(raw)
                    print(f"{profile},{n},{shape},{fmt},{len(raw)},{hashlib.sha256(raw).hexdigest()},{path.relative_to(out)}")


def check(oracle, writer_dir):
    expected = json.loads(oracle.read_bytes())
    for f in sorted(writer_dir.iterdir()):
        if f.is_file() and f.suffix[1:] in FORMATS:
            raw = f.read_bytes()
            verify(decode(raw, f.suffix[1:]), expected)
            print(f"{f.name},{len(raw)},{hashlib.sha256(raw).hexdigest()}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="action", required=True)
    m = sub.add_parser("make")
    m.add_argument("out", type=Path)
    m.add_argument("--profiles", nargs="+", choices=PROFILES, default=PROFILES)
    m.add_argument("--rows", nargs="+", type=int, default=[100, 1000, 10000])
    c = sub.add_parser("verify-writers")
    c.add_argument("oracle", type=Path)
    c.add_argument("writer_dir", type=Path)
    a = p.parse_args()
    if a.action == "make":
        make(a.out, a.profiles, a.rows)
    else:
        check(a.oracle, a.writer_dir)


if __name__ == "__main__":
    main()
