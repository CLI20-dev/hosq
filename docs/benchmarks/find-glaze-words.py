"""Find triples for which Glaze's three-key planner returns invalid.

Example (Glaze v8.3.0 or v9.1.0, C++23):
  python3 docs/benchmarks/find-glaze-words.py /path/to/glaze en_50k.txt --prefix re --length 7

Use a word list with one word per line, optionally followed by a frequency.
The example uses FrequencyWords, content/2018/en/en_50k.txt, at commit
525f9b560de45753a5ea01069454e72e9aa541c6. Triples use input order.
"""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

PLANNER = r"""
#include <glaze/glaze.hpp>
#include <array>
#include <iostream>
#include <string>
#include <vector>

int main() {
  std::vector<std::string> words;
  for (std::string w; std::cin >> w;) words.push_back(w);
  for (std::size_t i = 0; i < words.size(); ++i) {
    for (std::size_t j = i + 1; j < words.size(); ++j) {
      for (std::size_t k = j + 1; k < words.size(); ++k) {
        const std::array<glz::sv, 3> keys{words[i], words[j], words[k]};
        if (glz::make_keys_info(keys).type == glz::hash_type::invalid)
          std::cout << keys[0] << ' ' << keys[1] << ' ' << keys[2] << '\n';
      }
    }
  }
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("glaze", type=Path, help="Glaze checkout")
    parser.add_argument("word_list", type=Path)
    parser.add_argument("--prefix", default="")
    parser.add_argument("--length", type=int, required=True)
    args = parser.parse_args()
    words = {}
    for line in args.word_list.read_text(encoding="utf-8").splitlines():
        fields = line.split()
        if not fields:
            continue
        word = fields[0]
        if (len(word) == args.length and word.startswith(args.prefix)
                and word.isascii() and word.isalpha() and word.islower()):
            words[word] = None

    with tempfile.TemporaryDirectory() as temp:
        source = Path(temp) / "search.cc"
        binary = Path(temp) / "search"
        source.write_text(PLANNER, encoding="utf-8")
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++23", "-O2",
                        "-I", args.glaze / "include", source, "-o", binary], check=True)
        subprocess.run([binary], input="\n".join(words), text=True, check=True)


if __name__ == "__main__":
    main()
