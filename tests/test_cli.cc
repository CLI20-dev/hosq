#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "hosq/cli/reader.hh"
#include "hosq/hosq.hh"
#include "hosq/toml/reader.hh"

namespace {
using namespace hosq;
namespace t = hosq::types;
namespace cli = hosq::cli;

struct SimpleConfig {
  t::Optional<"host", t::value::String> host;
  t::Optional<"port", t::value::Uint16> port;
  t::Optional<"verbose", t::value::Bool> verbose;
  t::Optional<"include", t::value::Array<t::value::String>> include;
};

struct FullApp {
  cli::Desc<"Bind address",
            cli::Short<'H', t::Optional<"host", t::value::String>>>
      host;
  cli::Desc<"Listen port",
            cli::Short<'p', t::Optional<"port", t::value::Uint16>>>
      port;
  cli::Desc<"Verbose output",
            cli::Short<'v', t::Optional<"verbose", t::value::Bool>>>
      verbose;
  cli::Desc<"Worker count",
            cli::Short<'j', t::Optional<"jobs", t::value::Int32>>>
      jobs;
  cli::Positional<t::Optional<"files", t::value::Array<t::value::String>>> files;
};

TEST(CliReader, ParseSchemalessLongOptionsAndRepeatedArray) {
  SimpleConfig cfg;
  const auto err = hosq::parse<cli::Reader<>>(
      cfg, "--host=localhost --port 8080 --verbose --include a --include b");
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(*cfg.host, "localhost");
  EXPECT_EQ(*cfg.port, 8080U);
  EXPECT_TRUE((*cfg.verbose).value());
  EXPECT_EQ(*cfg.include, (std::vector<std::string>{"a", "b"}));
}

TEST(CliReader, ParseSchemaAwareShortOptionsClustersAndPositionals) {
  FullApp app;
  const auto err = hosq::parse<cli::Reader<FullApp>>(
      app, "-H 0.0.0.0 -p 9000 -vj4 a.json b.json");
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(*app.host, "0.0.0.0");
  EXPECT_EQ(*app.port, 9000U);
  EXPECT_TRUE((*app.verbose).value());
  EXPECT_EQ(*app.jobs, 4);
  EXPECT_EQ(*app.files, (std::vector<std::string>{"a.json", "b.json"}));
}

TEST(CliReader, HandlesNegatedFlagQuotesDoubleDashAndFromArgv) {
  FullApp app;
  const char* argv[] = {"mytool", "--no-verbose", "--host", "127.0.0.1",
                        "--",     "-weird name",  ""};
  const std::string line = cli::from_argv(7, argv);
  const auto err = hosq::parse<cli::Reader<FullApp>>(app, line);
  ASSERT_FALSE(err) << err.detail << " line=" << line;
  EXPECT_FALSE((*app.verbose).value());
  EXPECT_EQ(*app.host, "127.0.0.1");
  EXPECT_EQ(*app.files, (std::vector<std::string>{"-weird name", ""}));
}

TEST(CliReader, SameSchemaDecodesFromTomlAndCli) {
  FullApp from_toml;
  const auto err1 = hosq::parse<toml::Reader<>>(
      from_toml, "host = \"10.0.0.1\"\nport = 3000\njobs = 8\n");
  ASSERT_FALSE(err1) << err1.detail;
  EXPECT_EQ(*from_toml.host, "10.0.0.1");
  EXPECT_EQ(*from_toml.port, 3000U);
  EXPECT_EQ(*from_toml.jobs, 8);

  FullApp from_cli;
  const auto err2 =
      hosq::parse<cli::Reader<FullApp>>(from_cli, "-H 10.0.0.1 -p3000 -j 8");
  ASSERT_FALSE(err2) << err2.detail;
  EXPECT_EQ(*from_cli.host, "10.0.0.1");
  EXPECT_EQ(*from_cli.port, 3000U);
  EXPECT_EQ(*from_cli.jobs, 8);
}

TEST(CliReader, SupportsDottedNestedOptionsAndHelpGeneration) {
  struct Db {
    t::Optional<"host", t::value::String> host;
    t::Optional<"port", t::value::Uint16> port;
  };
  struct Nested {
    t::Field<"db",
             Elem<scan::object | decode::to<Db> | store::assign, encode::value>,
             t::allow_missing>
        db;
  };
  Nested n;
  const auto err =
      hosq::parse<cli::Reader<Nested>>(n, "--db.host db.local --db.port 5432");
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(*n.db->host, "db.local");
  EXPECT_EQ(*n.db->port, 5432U);

  const std::string text = cli::help<FullApp>("mytool", "Fast CLI processor");
  EXPECT_NE(text.find("Usage: mytool [OPTIONS] [files...]"), std::string::npos);
  EXPECT_NE(text.find("-p, --port <number>"), std::string::npos);
  EXPECT_NE(text.find("Listen port"), std::string::npos);
}

TEST(CliReader, RejectsMalformedInputs) {
  FullApp app;
  EXPECT_TRUE(hosq::parse<cli::Reader<FullApp>>(app, "--host \"unterminated"));
  EXPECT_TRUE(hosq::parse<cli::Reader<FullApp>>(app, "--port"));
  EXPECT_TRUE(hosq::parse<cli::Reader<FullApp>>(app, "-z"));
  EXPECT_TRUE(hosq::parse<cli::Reader<FullApp>>(app, "--port notanumber"));
}
}  // namespace
