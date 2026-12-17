"""Build the GitHub Pages sitemap from canonical documentation URLs."""

import argparse
import xml.etree.ElementTree as ET
from html.parser import HTMLParser
from pathlib import Path

DOCS = Path(__file__).resolve().parents[2] / "docs"
BASE = "https://gen740.github.io/hosq/"


class Head(HTMLParser):
    def __init__(self):
        super().__init__()
        self.urls = []
        self.descriptions = []

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if tag == "link" and attrs.get("rel") == "canonical":
            self.urls.append(attrs["href"])
        if tag == "meta" and attrs.get("name") == "description":
            self.descriptions.append(attrs["content"])


def sitemap():
    root = ET.Element("urlset", xmlns="http://www.sitemaps.org/schemas/sitemap/0.9")
    for file in sorted(DOCS.rglob("*.html")):
        path = file.relative_to(DOCS).as_posix()
        if path.startswith("benchmarks/"):  # Redirects to the independent results site
            continue
        url = BASE + (path.removesuffix("index.html") if file.name == "index.html" else path)
        head = Head()
        head.feed(file.read_text(encoding="utf-8").partition("</head>")[0])
        if head.urls != [url] or len(head.descriptions) != 1 or not head.descriptions[0].strip():
            raise ValueError(f"Check canonical URL and description in {path}")
        ET.SubElement(ET.SubElement(root, "url"), "loc").text = url
    ET.indent(root)
    return ET.tostring(root, encoding="utf-8", xml_declaration=True) + b"\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    target = DOCS / "sitemap.xml"
    if parser.parse_args().check:
        if target.read_bytes() != sitemap():
            raise SystemExit("Run python3 .github/scripts/sitemap.py to update docs/sitemap.xml")
    else:
        target.write_bytes(sitemap())
