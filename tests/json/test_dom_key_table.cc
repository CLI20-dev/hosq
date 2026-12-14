#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {

using StrictReader =
    hosq::json::Reader<hosq::json::enable<hosq::json::check_duplication> |
                       hosq::json::disable<hosq::json::jit>>;

TEST(JsonDomKeyTable, NestedGrowthCollisionAndEscapedDuplicates) {
  using namespace hosq;
  // The keys differ outside the sampled beginning, middle and end.
  const auto key = [](int i) -> std::string {
    return "abcdefgh" + std::to_string(1000 + i) + std::string(32, 'x');
  };
  std::string members;
  for (int i = 0; i < 258; ++i) {
    if (i) members += ',';
    members += "\"" + key(i) + "\":" + std::to_string(i);
    const int n = i + 1;
    if (n != 8 && n != 9 && n != 127 && n != 128 && n != 129 && n != 256 &&
        n != 257)
      continue;
    const auto child = "{" + members + "}";
    const auto prefix = "{" + members + ",\"nested\":[" + child + ",{" + members;
    for (bool borrow : {false, true}) {
      Dom doc;
      auto read = [&](std::string& input) -> Error {
        return borrow ? hosq::detail::parse_value<StrictReader>(
                            doc, input.data(), input.size())
                      : hosq::detail::parse_value<StrictReader>(
                            doc, std::string_view(input));
      };
      auto input = prefix + "}],\"tail\":true}";
      ASSERT_FALSE(read(input)) << n;
      EXPECT_EQ(doc["nested"][1][key(i)].as<DomKind::Int64>(), i);
      for (const auto& duplicate : {key(0), "\\u0061" + key(i).substr(1)}) {
        auto inner = prefix + ",\"" + duplicate + "\":0}]}";
        auto outer = prefix + "}],\"" + duplicate + "\":0}";
        EXPECT_EQ(read(inner).code, ErrorCode::duplicate_member) << n;
        EXPECT_EQ(read(outer).code, ErrorCode::duplicate_member) << n;
      }
    }
  }
}

}  // namespace
