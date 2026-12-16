"""Recreate the benchmark inputs in the build tree and verify their exact bytes."""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
from pathlib import Path

BENCH = Path(__file__).resolve().parents[1]


def documents():
    yield "service-config", {
        "service": "catalog-api", "listen": {"host": "127.0.0.1", "port": 8443, "encrypted": True},
        "retry": {"max_attempts": 4, "backoff_ms": 125}, "enabled": True,
        "origins": ["https://catalog.example.org", "https://preview.example.org"],
    }
    yield "station-window", {
        "station_code": "SFO-04", "first_epoch_ms": 1785542400000, "sample_period_ms": 250,
        "celsius": [(i % 157 - 56) / 8 for i in range(2048)],
        "pressure_pa": [100180 + (i * 23) % 1013 for i in range(2048)],
        "quality_flags": [int(i % 43 == 0) for i in range(2048)],
    }
    yield "order-ledger", {
        "merchant": "Harbor Market", "orders": [
            {"order_number": 4700000000 + i, "currency": ["USD", "EUR", "JPY"][i % 3],
             "paid": i % 5 != 0, "items": [
                {"sku": f"BK-{(i * 73 + j * 11) % 901:04}", "quantity": 1 + (i + j) % 8,
                 "unit_cents": 145 + (i * 249 + j * 119) % 12820}
                for j in range(i % 9)]} for i in range(128)],
    }
    sections = ["account", "checkout", "search", "notifications", "library", "profile", "workspace", "editor"]
    actions = {"save": "変更を保存", "cancel": "キャンセル", "open": "開く", "close": "閉じる",
               "continue": "次に進む", "back": "戻る", "help": "ヘルプ", "refresh": "更新"}
    yield "translation-map", {
        "locale": "ja-JP", "fallback_locale": "en",
        "messages": {f"{section}.{action}": label for section in sections for action, label in actions.items()},
    }
    yield "route-network", {
        "agency": "Bay Transit",
        "stops": [{"code": f"S{i:03}", "latitude": 37.5 + i / 1024, "longitude": -122.25 - i / 512}
                  for i in range(96)],
        "routes": [{"line": f"L{i + 1}", "accessible": i % 6 != 0,
                    "stops": [f"S{(i * 7 + j * 3) % 96:03}" for j in range(3 + i % 12)]}
                   for i in range(24)],
    }


def prepare(root, profiles, workloads, seed=None, ordered=False):
    names = []
    for name, doc in documents():
        names.append(name)
        path = root / "json" / name / "input.json"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes((json.dumps(doc, ensure_ascii=False, indent=2) + "\n").encode())
    for name in ("geonames", "natural-earth"):
        names.append(name)
        relative = Path("json") / name / "input.json"
        source = BENCH / "read" / relative
        path = root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, path)
    subprocess.run([profiles, root, "ordered" if ordered else str(seed or 0)], check=True)
    extra = ["--ordered"] if ordered else []
    if seed is not None:
        extra = ["--seed", str(seed)]
    subprocess.run([workloads, root, *extra, *names], check=True)


def verify_text_profiles(root):
    def records(case):
        data = json.loads((root / "json" / case / "input.json").read_bytes())
        values = [row["name"] for row in data["records"]]
        # A record number alone must not make repeated text appear unique.
        if len(values) != 512 or len({re.sub(r"[0-9]+", "", s) for s in values}) != 512:
            raise ValueError(f"{case} needs 512 distinct bodies even without digits")
        return data["records"]

    escapes = set('"\\\n\t')
    runs = set()
    for row in records("escaped-text"):
        text = row["name"]
        manifest = json.loads(text)
        files = manifest["files"]
        if (not manifest["project"] or not 4 <= len(files) <= 7
                or len(set(files)) != len(files)
                or not all(re.fullmatch(r"C:\\src\\(?:[a-z0-9]+\\){1,4}[\w.]+", path)
                           for path in files)):
            raise ValueError("Expected a JSON manifest with distinct Windows paths")
        run = "".join(c for c in text if c in escapes)
        if not text.isascii() or set(run) != escapes or len(run) * 4 < len(text) or run in runs:
            raise ValueError("Expected distinct, escape-dense ASCII manifests")
        runs.add(run)

    entry = re.compile(
        r'(?:192\.0\.2|198\.51\.100|203\.0\.113)\.\d+ - - '
        r'\[\d\d/Oct/2025:\d\d:\d\d:\d\d \+0000\] '
        r'"(?:GET|HEAD) /[^ "\n]* HTTP/1\.1" (?:200|301|304|404) (?:\d+|-)\n'
    )
    for left, right in zip(records("long-ascii"), records("long-escaped")):
        plain, log = left.pop("name"), right.pop("name")
        if left != right:
            raise ValueError("Non-text fields must match across the log profiles")
        if (len(plain) != 4096 or not plain.isprintable() or not plain.isascii()
                or escapes.intersection(plain)):
            raise ValueError("Expected 4 KiB of plain printable ASCII")
        if not all(entry.fullmatch(line) for line in log.splitlines(keepends=True)):
            raise ValueError("Expected complete Common Log Format entries")
        control = log.replace('] "', '] [').replace('HTTP/1.1"', 'HTTP/1.1]').replace('\n', ' ')
        if control != plain:
            raise ValueError("Paired logs must differ only in request delimiters and newlines")


def verify(root):
    expected = {}
    for line in (BENCH / "inputs.sha256").read_text().splitlines():
        digest, name = line.split("  ", 1)
        expected[name] = digest
    actual = {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
              for p in root.glob("*/*/input.*")}
    drift = sorted(k for k in expected.keys() | actual.keys() if expected.get(k) != actual.get(k))
    if drift:
        raise SystemExit("Fixture mismatch. Use the pinned Nix generators or review the bytes before "
                         "updating inputs.sha256.\n" + "\n".join(drift))
    verify_text_profiles(root)
    print(f"Verified {len(actual)} benchmark inputs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("generators", nargs="*", type=Path)
    order = parser.add_mutually_exclusive_group()
    order.add_argument("--ordered", action="store_true", help="preserve source and record field order")
    order.add_argument("--seed", type=int, help="shuffle all formats in a new directory")
    args = parser.parse_args()
    root = args.directory
    if args.seed is not None or args.ordered:
        if args.generators or (args.seed is not None and not 0 <= args.seed < 2**32):
            parser.error("use the built generators and a uint32 seed for shuffled inputs")
        build = BENCH.parents[1] / "build" / "bench"
        if root.exists():
            parser.error("choose a new directory for generated inputs")
        prepare(root, build / "generate_inputs", build / "generate_workloads", args.seed, args.ordered)
        verify_text_profiles(root)
        print(f"Generated inputs in {root}")
    else:
        if len(args.generators) == 2:
            prepare(root, *args.generators)
        elif args.generators:
            parser.error("provide both generators or neither")
        verify(root)
