#pragma once

#include <iterator>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto escaped_text() -> PlainDoc {
  auto out = mixed_types();
  // A JSON file manifest carried as text. Indentation, field names and
  // Windows paths all require escaping in the outer JSON string.
  constexpr const char* projects[] = {"Atlas", "Delta", "Harbor", "Beacon", "Grove", "Aurora"};
  constexpr const char* dirs[][6] = {{"api", "ui", "lib", "db", "web", "cli"},
                                     {"src", "test", "docs", "tools", "build", "data"},
                                     {"core", "net", "io", "util", "math", "sys"},
                                     {"debug", "release", "win", "x64", "arm", "dev"}};
  constexpr const char* files[] = {"main.cc", "config.hh", "logo.svg", "app.css",   "index.ts",
                                   "view.js", "README.md", "test.cc",  "input.csv", "schema.json"};
  std::mt19937 rng(0x39b8d21u);
  const auto pick = [&](const auto& list) { return list[rng() % std::size(list)]; };
  std::set<std::vector<int>> shapes;
  for (auto& row : out.records) {
    // Path depths determine the sequence of escapes. Vary it for every row.
    std::vector<int> depths;
    for (int attempts = 0;; ++attempts) {
      if (attempts == 10000) throw std::runtime_error("no distinct manifest shape");
      depths.resize(4 + rng() % 4);
      for (auto& depth : depths) depth = 1 + rng() % std::size(dirs);
      if (shapes.insert(depths).second) break;
    }
    auto& name = row.name;
    name = "{\n\t\"project\": \"";
    name += pick(projects);
    name += "\",\n\t\"files\": [\n";
    const auto first = rng() % std::size(files);
    for (std::size_t i = 0; i < depths.size(); ++i) {
      if (i) name += ",\n";
      name += "\t\t\"C:\\\\src\\\\";
      for (int j = 0; j < depths[i]; ++j) {
        name += pick(dirs[j]);
        name += "\\\\";
      }
      name += files[(first + i) % std::size(files)];
      name += '"';
    }
    name += "\n\t]\n}";
  }
  return out;
}

}  // namespace hosq_bench
