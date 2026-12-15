"""Generate one reproducible JSON DOM tree per benchmark seed."""

import argparse
import hashlib
import json
import random
import string
import sys

SHA256 = (
    "e6c76bde633079bbdee993256945e270239bcf97757357d048d3ab0a4e66655d",
    "3caae2fa0d49526bee5e38384151b975278478b64649376a60c905f8373de6e7",
    "15e0f9c69de8dcd6ea654ca8bc69e80e7c0ccb34dbf0d294706d80798aea17f9",
    "6ef7fc50ca3de5208bd0694e615e87b199d02b9f8942fcf28dbe1a95be6d29a0",
    "f655ee4e3326d2ec39d8e3070ae08b53c43a26a8e09f7fed0236b7f5f3358f9c",
    "3fdfcce810a2496ad57adcbfbfe5570fe2c3f3e0ced920a59fd421077d74066c",
    "6cc954595a7dd66d416ed56d61aefb1e25837cfb94d3ed88c1fa9335e34757de",
)
DEFAULT_SEEDS = len(SHA256)
WORDS = "id name type parent version enabled count path label tags min max x y z".split()
TEXT = ("café", "住所", "東京", "Δ", "العربية", "🌱", "서울", "e\u0301", "हिन्दी")
ESCAPES = ('"', "\\", "\t", "\n", "\r\n", "\b", "\x03")


def tree(seed=0):
    rng = random.Random(seed)

    def token(n):
        return "".join(rng.choices(string.ascii_letters + string.digits, k=n))

    def key():
        # Reuse some field names across objects, with no fixed position suffix.
        mode = rng.randrange(10)
        if mode < 3:
            return rng.choice(WORDS)
        name = token(rng.randint(1, 15))
        if mode < 6:
            return name
        part = rng.choice((WORDS, WORDS, TEXT, ESCAPES))
        return rng.choice(part) + rng.choice(("_", "-", ".", "")) + name

    def leaf():
        mode = rng.randrange(12)
        if mode == 0:
            return None
        if mode == 1:
            return bool(rng.getrandbits(1))
        if mode < 4:
            return rng.randint(-9999, 9999)
        if mode == 4:
            return rng.randint(-(1 << 62), (1 << 62) - 1)
        if mode < 8:
            exponent = rng.randint(-45, 30) if mode == 7 else -rng.randint(1, 7)
            return float(f"{rng.randint(-99999999, 99999999)}e{exponent}")
        if mode == 8:
            return token(rng.randrange(24))
        words = [token(rng.randint(1, 12)) for _ in range(rng.randint(2, 8))]
        parts = (TEXT, ESCAPES, TEXT + ESCAPES)[mode - 9]
        for _ in range(rng.randint(1, 4)):
            words.insert(rng.randrange(len(words) + 1), rng.choice(parts))
        return " ".join(words)

    def branch(depth):
        if depth == 15 or (depth >= 6 and rng.randrange(5) < 2):
            return leaf()
        size = rng.choice((0, 1, 1, 2, 2, 2, 3, 5))
        if rng.randrange(2):
            return [branch(depth + 1) for _ in range(size)]
        obj = {}
        while len(obj) < size:
            name = key()
            if name not in obj:
                obj[name] = branch(depth + 1)
        return obj

    roots = [branch(1) for _ in range(12)]
    data = json.dumps(
        roots, ensure_ascii=False, allow_nan=False, separators=(",", ":")
    ).encode()
    if 0 <= seed < DEFAULT_SEEDS and hashlib.sha256(data).hexdigest() != SHA256[seed]:
        raise ValueError(f"unexpected irregular tree for seed {seed}")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seed", type=int, default=0)
    sys.stdout.buffer.write(tree(parser.parse_args().seed))
