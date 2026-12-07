"""Read editable source cases and checked-in matrix fixtures."""

import json
from pathlib import Path

MATRIX_DIR = Path(__file__).resolve().parent / "matrix"


def read_case(path: Path, suffix: str = ".json") -> dict:
    case = json.loads(path.read_text(encoding="utf-8"))
    if path.name != case["id"] + suffix:
        raise ValueError(f"{path}: filename must match case ID {case['id']!r}")
    return case


def load_generated(root: Path) -> dict:
    groups = {"valid": [], "schema-invalid": [], "wire-invalid": []}
    for folder in sorted(p for p in root.iterdir() if p.is_dir()):
        path = folder / "case.json"
        case = json.loads(path.read_text(encoding="utf-8"))
        if path.parent.name != case["id"]:
            raise ValueError(f"{path}: directory must match case ID {case['id']!r}")
        groups[case["kind"]].append(case)
    if not groups["valid"]:
        raise ValueError(f"no valid matrix cases in {root}")
    return groups
