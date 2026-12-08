"""Recreate the five schema workloads' canonical JSON documents."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / "read" / "json"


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


if __name__ == "__main__":
    for name, doc in documents():
        path = ROOT / name / "input.json"
        path.parent.mkdir(exist_ok=True)
        path.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n")
