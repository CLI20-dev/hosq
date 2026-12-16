#pragma once

#include <cstdio>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>

#include "cases/mixed-types.hh"

namespace hosq_bench {

// Synthetic Apache Common Log Format with RFC 5737 documentation addresses.
// The plain control changes only request delimiters and line separators.
inline auto access_logs(bool quoted) -> PlainDoc {
  auto out = mixed_types();
  constexpr const char* networks[] = {"192.0.2", "198.51.100", "203.0.113"};
  constexpr const char* paths[] = {"/",
                                   "/index.html",
                                   "/docs/",
                                   "/help/contact",
                                   "/favicon.ico",
                                   "/assets/theme.css",
                                   "/assets/fonts/regular.woff2",
                                   "/media/cover.webp",
                                   "/api/catalog?page=2",
                                   "/static/site.js",
                                   "/news/archive/2025/10",
                                   "/products/office/chairs",
                                   "/gallery/architecture",
                                   "/robots.txt",
                                   "/assets/images/home/banner-small.webp",
                                   "/api/collections/featured.json",
                                   "/docs/reference/configuration/quick-start.html"};
  constexpr int statuses[] = {200, 200, 200, 200, 200, 200, 200, 200, 304, 404, 301};
  std::mt19937 rng(0x912f8c63u);
  const auto pick = [&](const auto& list) { return list[rng() % std::size(list)]; };
  constexpr std::size_t bytes = 4096;
  for (std::size_t i = 0; i < out.records.size(); ++i) {
    auto& log = out.records[i].name;
    log.clear();
    log.reserve(bytes);
    int seconds = static_cast<int>(i) * 1800;
    // Retry the last few lines until a whole entry ends at byte 4096.
    std::size_t prefix = 0;
    int prefix_time = seconds;
    for (int attempts = 0; log.size() < bytes; ++attempts) {
      if (attempts == 10000) throw std::runtime_error("cannot fill access log");
      if (log.size() < bytes - 512) {
        prefix = log.size();
        prefix_time = seconds;
      }
      seconds += rng() % 10;
      const auto network = pick(networks);
      const int host = 1 + rng() % 254;
      const bool head = rng() % 13 == 0;
      const auto path = pick(paths);
      const auto status = pick(statuses);
      const auto size = head || status == 304 ? "-" : std::to_string(90 + rng() % 810000);
      char line[192];
      const int n =
          std::snprintf(line, sizeof line,
                        "%s.%d - - [%02d/Oct/2025:%02d:%02d:%02d +0000] %c%s "
                        "%s HTTP/1.1%c %d %s%c",
                        network, host, 1 + seconds / 86400, seconds / 3600 % 24, seconds / 60 % 60,
                        seconds % 60, quoted ? '"' : '[', head ? "HEAD" : "GET", path,
                        quoted ? '"' : ']', status, size.c_str(), quoted ? '\n' : ' ');
      if (n < 0 || static_cast<std::size_t>(n) >= sizeof line)
        throw std::runtime_error("invalid access log line");
      if (log.size() + n > bytes) {
        log.resize(prefix);
        seconds = prefix_time;
      } else {
        log.append(line, n);
      }
    }
  }
  return out;
}

inline auto long_ascii() -> PlainDoc { return access_logs(false); }

}  // namespace hosq_bench
