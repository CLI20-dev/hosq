"""Build the two geographic JSON sources from local, pinned source files."""

import argparse
import hashlib
import json
from pathlib import Path
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1] / "read" / "json"


def checked(path, digest):
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f"{path} differs from the source snapshot in bench/README.md")
    return path


def save(name, document):
    path = ROOT / name / "input.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    data = json.dumps(document, ensure_ascii=False, allow_nan=False, separators=(",", ":"))
    path.write_bytes(data.encode("utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("land", type=Path)
    parser.add_argument("cities", type=Path)
    args = parser.parse_args()

    land = checked(args.land, "e874b27a51d146452be360cafb3cc50c86001074a67d534113e6534682f9826b")
    collection = json.loads(land.read_bytes())
    # Keep one homogeneous geometry type for both static schemas.
    collection["features"] = [
        feature for feature in collection["features"]
        if feature["geometry"]["type"] == "Polygon"
    ]
    save("natural-earth", collection)

    cities = checked(args.cities, "17723269d8c0b6fae2eca795e8825b5a4e1d3964bf34996773efd9656e8a8d9a")
    records = []
    with ZipFile(cities) as archive, archive.open("cities15000.txt") as rows:
        for row in rows:
            fields = row.decode("utf-8").split("\t")
            population = int(fields[14])
            if population >= 50000:
                records.append({
                    "id": int(fields[0]), "name": fields[1], "ascii_name": fields[2],
                    "latitude": float(fields[4]), "longitude": float(fields[5]),
                    "country": fields[8], "population": population, "timezone": fields[17],
                })
    save("geonames", {"cities": records})


if __name__ == "__main__":
    main()
