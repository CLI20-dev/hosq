#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {

using StrictReader =
    hosq::json::Reader<hosq::json::enable<hosq::json::check_duplication> |
                       hosq::json::disable<hosq::json::jit>>;
using NoJitReader = hosq::json::Reader<hosq::json::disable<hosq::json::jit>>;

TEST(JsonDomKeyScan, WordBoundariesAndDecodedEquality) {
  using namespace hosq;
  for (int n :
       {0, 1, 7, 8, 9, 15, 16, 17, 23, 24, 25, 31, 32, 33, 63, 64, 65, 255}) {
    const std::string prefix(n, 'a');
    for (bool borrow : {false, true}) {
      auto check = [&](std::string wire, std::string decoded) -> void {
        auto input = "[{\"" + prefix + wire + "\":42}]";
        Dom doc;
        const auto err = borrow ? hosq::detail::parse_value<NoJitReader>(
                                      doc, input.data(), input.size())
                                : hosq::detail::parse_value<NoJitReader>(
                                      doc, std::string_view(input));
        ASSERT_FALSE(err) << n;
        if (!borrow) input.assign(input.size(), '#');
        EXPECT_EQ(doc[0][prefix + decoded].as<DomKind::Int64>(), 42) << n;
      };
      check("", "");
      check("語", "語");
      check("\\u8a9e", "語");
      check("\\\"", "\"");
      check("\x7f", "\x7f");
      auto pair = "[{\"" + prefix + "語\":1,\"" + prefix + "\\u8a9e\":2}]";
      Dom doc;
      const auto err = borrow ? hosq::detail::parse_value<StrictReader>(
                                    doc, pair.data(), pair.size())
                              : hosq::detail::parse_value<StrictReader>(
                                    doc, std::string_view(pair));
      EXPECT_EQ(err.code, ErrorCode::duplicate_member) << n;
    }
  }
}

}  // namespace
