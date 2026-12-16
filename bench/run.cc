#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hosq/document.hh"
#include "hosq/format/cli/reader.hh"

namespace {
namespace cli = hosq::cli;
namespace t = hosq::types;
namespace fs = std::filesystem;

struct Options {
  cli::Positional<hosq::Default<"target", t::String>> target{""};
  cli::Desc<"Show this help", cli::Short<'h', hosq::Default<"help", t::Bool>>>
      help{false};
  cli::Desc<"List available targets", hosq::Default<"list", t::Bool>> list{
      false};
  cli::Desc<"Compile without running", hosq::Default<"build-only", t::Bool>>
      build_only{false};
  cli::Desc<"Key order: ordered or shuffled", hosq::Optional<"order", t::String>>
      order;
  cli::Desc<"Shuffle keys with this seed", hosq::Optional<"seed", t::Uint32>>
      seed;
};

int execute(std::vector<std::string> args, bool building = false) {
  std::vector<char*> argv;
  for (auto& arg : args) argv.push_back(arg.data());
  argv.push_back(nullptr);
  const auto child = fork();
  if (child < 0) {
    std::perror("fork");
    return 1;
  }
  if (!child) {
    if (building) dup2(STDERR_FILENO, STDOUT_FILENO);
    execv(argv.front(), argv.data());
    std::perror(argv.front());
    _exit(127);
  }
  int status;
  while (waitpid(child, &status, 0) < 0) {
    if (errno != EINTR) {
      std::perror("waitpid");
      return 1;
    }
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

int usage(int code) {
  std::cout << cli::help<Options>("./run", "Build and run HOSQ benchmarks")
            << "\n  ./run json/station-window --order ordered\n"
               "  ./run json/all --seed 42\n"
               "  ./run all -- --benchmark_min_time=0.01s\n"
               "  ./run dom -- --benchmark_filter=lookup\n"
               "\nArguments after -- go to Google Benchmark.\n";
  return code;
}

}  // namespace

int main(int argc, char** argv) {
  int end = 1;
  while (end < argc && std::string_view(argv[end]) != "--") ++end;
  hosq::Document<Options> opts;
  opts.assign(cli::from_argv(end, argv));
  if (auto error = hosq::parse<cli::Reader<Options>>(opts)) {
    std::cerr << error.detail << '\n';
    return usage(2);
  }
  if (*opts->help || argc == 1) return usage(0);

  const fs::path root = HOSQ_BENCH_SOURCE;
  std::ifstream inputs(root / "support/inputs.sha256");
  std::map<std::string, std::set<std::string>> cases;
  for (std::string hash, path; inputs >> hash >> path;) {
    const auto dir = fs::path(path).parent_path();
    cases[dir.parent_path().string()].insert(dir.filename().string());
  }
  if (cases.empty()) {
    std::cerr << "Missing input manifest\n";
    return 1;
  }
  if (*opts->list) {
    std::cout << "all\ndom\n";
    for (const auto& [format, names] : cases) {
      std::cout << format << "/all\n";
      for (const auto& name : names) std::cout << format << '/' << name << '\n';
    }
    return 0;
  }

  const std::string target(*opts->target);
  const auto slash = target.find('/');
  const auto format = target.substr(0, slash);
  auto name = target.substr(slash == std::string::npos ? 0 : slash + 1);
  std::vector<std::string> binaries;
  if (target == "all") {
    for (const auto& [fmt, names] : cases)
      binaries.push_back("hosq_bench_" + fmt);
  } else if (target == "dom") {
    binaries.push_back("hosq_bench_dom");
  } else if (slash != std::string::npos && cases.contains(format) &&
             (name == "all" || cases.at(format).contains(name))) {
    std::ranges::replace(name, '-', '_');
    binaries.push_back(name == "all" ? "hosq_bench_" + format
                                     : format + "_" + name);
  } else {
    std::cerr << "Unknown target '" << target << "'. See ./run --list\n";
    return 2;
  }

  if (opts->order || opts->seed) {
    const auto order = (*opts->order).value_or("shuffled");
    if (target == "dom" || (order != "ordered" && order != "shuffled") ||
        (order == "ordered" && opts->seed)) {
      std::cerr << "Use --order ordered or --order shuffled [--seed N] on "
                   "format cases.\n";
      return 2;
    }
    unsetenv("HOSQ_BENCH_SEED");
    setenv("HOSQ_BENCH_ORDER", std::string(order).c_str(), 1);
    if (opts->seed)
      setenv("HOSQ_BENCH_SEED", std::to_string(**opts->seed).c_str(), 1);
  }

  const auto result = execute({(root / "setup.sh").string(),
                               target == "all" ? "suite" : binaries.front()},
                              true);
  if (result || *opts->build_only) return result;
  for (const auto& binary : binaries) {
    std::vector<std::string> command{
        (fs::path(HOSQ_BENCH_BUILD) / binary).string()};
    if (end < argc) command.insert(command.end(), argv + end + 1, argv + argc);
    if (int rc = execute(std::move(command))) return rc;
  }
}
