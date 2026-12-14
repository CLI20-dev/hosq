"""Emit compact DOM routing fixtures. Optional --compact checks their provenance."""

import argparse
import hashlib
import itertools
import json
from pathlib import Path

COMPACT = "9592597c0cb898aca1eb3549ed31b50088f32e0f581d1bfaa79f4a7610171482"
KEYS = "id id_str name screen_name location description url protected listed_count".split()
IDS = "30131233001973167542086420208643"
FIRST = ("345678903", "012345625", "123456736", "34", "12")


def verify_source(path):
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != COMPACT:
        raise ValueError("expected the pinned compact Twitter input")
    serial = itertools.count()

    def reduce_leaf(x):
        if isinstance(x, list):
            return [reduce_leaf(v) for v in x]
        if isinstance(x, dict):
            return {k: reduce_leaf(v) for k, v in x.items()}
        return next(serial) % 10

    users = [s["user"] for s in reduce_leaf(json.loads(raw))["statuses"]]
    assert next(serial) == 11600 and len(users) == 100
    eligible = [k for k in users[0] if len(k) <= 12 and
                all(type(u.get(k)) is int for u in users)]
    assert eligible[:9] == KEYS
    assert "".join(str(u["id"]) for u in users[:32]) == IDS
    for u, digits in zip(users, FIRST):
        keys = KEYS[:len(digits)]
        assert [k for k in u if k in keys] == keys
        assert "".join(str(u[k]) for k in keys) == digits


def encode(rows):
    raw = json.dumps(rows, separators=(",", ":")).encode()
    assert json.loads(raw, object_pairs_hook=list) == [list(r.items()) for r in rows]
    assert all(type(v) is int and 0 <= v <= 9 for r in rows for v in r.values())
    return raw


def fixtures():
    rows = [dict(zip(KEYS, map(int, digits))) for digits in FIRST]
    narrow = [{k: row[k] for k in KEYS[:2]} for row in rows]
    yield "full", encode(narrow)
    for name, i in (("drop", 1), ("last", -1)):
        changed = [r.copy() for r in narrow]
        del changed[i]["id_str"]
        assert sum(map(len, changed)) == 9
        yield name, encode(changed)
    for n in (6, 8, 32):
        raw = encode([{"id": int(d)} for d in IDS[:n]])
        edited = raw.replace(b'},{"id"', b'},{"ix"', 1)
        assert len(raw) == len(edited) == 9 * n + 1
        assert edited.replace(b'"ix"', b'"id"') == raw and edited != raw
        yield f"flat{n}", raw
        yield f"one{n}", edited
    for width in (8, 9):
        yield f"width{width}", encode([{k: r[k] for k in KEYS[:width]} for r in rows[:3]])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--compact", type=Path)
    args = parser.parse_args()
    if args.compact:
        verify_source(args.compact)
    args.out.mkdir(parents=True, exist_ok=True)
    for name, data in fixtures():
        with (args.out / (name + ".json")).open("xb") as f:
            f.write(data)
