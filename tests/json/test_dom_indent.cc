#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {

using StrictReader =
    hosq::json::Reader<hosq::json::enable<hosq::json::check_duplication> |
                       hosq::json::disable<hosq::json::jit>>;

TEST(JsonDomIndent, SpaceRunsAndTruncatedMembers) {
  using namespace hosq;
  for (int width = 0; width <= 33; ++width) {
    const std::string gap = "\n" + std::string(width, ' ');
    for (bool borrow : {false, true}) {
      Dom doc;
      auto read = [&](std::string& input) -> Error {
        return borrow ? hosq::detail::parse_value<StrictReader>(
                            doc, input.data(), input.size())
                      : hosq::detail::parse_value<StrictReader>(
                            doc, std::string_view(input));
      };
      auto prefix = "{\n  \"padding\":\"" + std::string(520, 'x') + "\"," + gap;
      auto input = prefix + "\t\r\n \"a\":" + gap + "[1," + gap + "2" + gap +
                   "]" + gap + "}";
      ASSERT_FALSE(read(input)) << width;
      EXPECT_EQ(doc["a"][1].as<DomKind::Int64>(), 2);
      auto duplicate = prefix + "\"a\":1," + gap + R"("\u0061":2})";
      EXPECT_EQ(read(duplicate).code, ErrorCode::duplicate_member);
      auto invalid = prefix + "\v\"a\":0}";
      EXPECT_TRUE(read(invalid));
      EXPECT_TRUE(read(prefix));
    }
  }
}

}  // namespace
