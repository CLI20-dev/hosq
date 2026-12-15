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

auto wide_prefix() -> std::string {
  std::string row = "{";
  for (int i = 0; i < 40; ++i) {
    if (i) row += ',';
    row += "\"field" + std::to_string(i) + "\":false";
  }
  std::string prefix = "[";
  for (int i = 0; i < 160; ++i) prefix += row + "},";
  return prefix;
}

TEST(JsonDomDense, OwnershipAndStopsAcrossBlocks) {
  using namespace hosq;
  auto prefix = wide_prefix() + R"({"text":")";
  ASSERT_GT(prefix.size(), 65536u);
  for (int i = 0; i < 64; ++i) {
    const auto start = prefix + std::string(i, ' ');
    auto wire = start + "𐀀\\n\\\"中\\uD800\\uDC00\"}]";
    Dom doc;
    ASSERT_FALSE(
        hosq::detail::parse_value<NoJitReader>(doc, std::string_view(wire)))
        << i;
    wire.assign(wire.size(), '#');
    EXPECT_EQ(doc[160]["text"].as<DomKind::String>(),
              std::string(i, ' ') + "𐀀\n\"中𐀀");
    // Exercise invalid sequences straddling the last vector and block.
    if ((start.size() - 1) % 16 != 15) continue;
    for (auto invalid : {"\xf0\x90\x80", "\xed\xa0\x80", "\x01", "\\uDC00",
                         "\\q", "\xc0\x80", "\xe2"}) {
      auto bad = start + invalid + std::string(80, 'a') + "\"}]";
      Dom other;
      EXPECT_TRUE(
          hosq::detail::parse_value<NoJitReader>(other, std::string_view(bad)))
          << i;
    }
  }
}

TEST(JsonDomDense, CollisionScopeGrowthAndDecodedEquality) {
  using namespace hosq;
  const auto key = [](int i) -> std::string {
    return "abcdefgh" + std::to_string(1000 + i) + std::string(32, 'z');
  };
  const auto prefix = wide_prefix();
  std::string fields;
  for (int i = 0; i < 514; ++i) {
    if (i) fields += ',';
    fields += "\"" + key(i) + "\":" + std::to_string(i);
    if (i != 254 && i != 255 && i != 256 && i != 512) continue;
    auto head = prefix + "{" + fields + ",\"nested\":{" + fields + "}";
    auto valid = head + "}]";
    Dom doc;
    ASSERT_FALSE(
        (hosq::detail::parse_value<StrictReader>(doc, std::string_view(valid))));
    EXPECT_EQ(doc[160]["nested"][key(i)].as<DomKind::Int64>(), i);
    for (auto duplicate : {key(0), "\\u0061" + key(i).substr(1)}) {
      auto bad = head + ",\"" + duplicate + "\":0}]";
      Dom other;
      EXPECT_EQ(
          (hosq::detail::parse_value<StrictReader>(other, std::string_view(bad)))
              .code,
          ErrorCode::duplicate_member);
    }
  }
}

TEST(JsonDomDense, IndentationOnDescentAndBetweenArrayValues) {
  using namespace hosq;
  auto prefix = wide_prefix();
  prefix.insert(1, "\n  ");
  for (int width : {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 31, 32}) {
    const auto gap = "\n" + std::string(width, ' ');
    auto head = prefix + gap + "{" + gap + "\"a\": [" + gap + "0," + gap;
    auto input = head + "\t\r\n 1" + gap + "]" + gap + "}" + gap + "]";
    Dom doc;
    ASSERT_FALSE(
        hosq::detail::parse_value<NoJitReader>(doc, std::string_view(input)))
        << width;
    EXPECT_EQ(doc[160]["a"][1].as<DomKind::Int64>(), 1);
    auto invalid = head + "\v1]}]";
    Dom other;
    EXPECT_TRUE(
        hosq::detail::parse_value<NoJitReader>(other, std::string_view(invalid)))
        << width;
  }
}

TEST(JsonDomDense, BorrowedRepeatsReferenceTheirOwnWireBytes) {
  using namespace hosq;
  const auto row = std::string(R"({"n\u006fte":"晴れ\n\uD83D\uDE03","pad":")") +
                   std::string(140, 'p') + R"(","":9})";
  auto text = "#" + wide_prefix() + row + "," + row + "]!";
  const auto first = text.find("晴れ");
  const auto second = text.rfind("晴れ");
  ASSERT_NE(first, second);
  Dom doc;
  ASSERT_FALSE(hosq::detail::parse_value<NoJitReader>(doc, text.data() + 1,
                                                      text.size() - 2));
  auto b = doc[161]["note"].as<DomKind::String>();
  auto a = doc[160]["note"].as<DomKind::String>();
  ASSERT_TRUE(a);
  ASSERT_TRUE(b);
  EXPECT_EQ(a->data(), text.data() + first);
  EXPECT_EQ(b->data(), text.data() + second);
  EXPECT_EQ(*a, "晴れ\n😃");
  EXPECT_EQ(*b, *a);
  EXPECT_EQ(doc[161][""].as<DomKind::Int64>(), 9);
  EXPECT_EQ(text.front(), '#');
  EXPECT_EQ(text.back(), '!');
  doc.compact();
  text.assign(text.size(), '?');
  EXPECT_EQ(doc[160]["note"].as<DomKind::String>(), "晴れ\n😃");
  EXPECT_EQ(doc[161]["pad"].as<DomKind::String>(), std::string(140, 'p'));
}

TEST(JsonDomDense, BorrowedShortFinalKeysAndErrors) {
  using namespace hosq;
  const auto prefix = wide_prefix();
  for (int n = 0; n < 8; ++n) {
    const auto key = std::string(n, 'k');
    auto input = prefix + "{\"" + key + "\":0}]";
    Dom doc;
    ASSERT_FALSE(
        hosq::detail::parse_value<NoJitReader>(doc, input.data(), input.size()));
    EXPECT_EQ(doc[160][key].as<DomKind::Int64>(), 0);
  }
  for (const auto* tail : {R"({"k":0,"\u006b":1}])", R"({"x":"\uD800"}])",
                           "{\"a\":\"\xf0\x90\x80\"}]", "{\"\": }]", "{}",
                           "{\"k\"}", "{\"k\":true} \n", "{\"x\":0}]"}) {
    auto bytes = prefix + tail;
    Dom owned, borrowed;
    auto a =
        hosq::detail::parse_value<StrictReader>(owned, std::string_view(bytes));
    auto b = hosq::detail::parse_value<StrictReader>(borrowed, bytes.data(),
                                                     bytes.size());
    EXPECT_EQ(a.code, b.code);
    EXPECT_EQ(a.offset, b.offset);
    EXPECT_EQ(a.detail, b.detail);
    EXPECT_EQ(a.path, b.path);
    if (!a) EXPECT_EQ(owned, borrowed);
  }
}

TEST(JsonDomDense, BorrowedWindowBoundaries) {
  using namespace hosq;
  const auto prefix = wide_prefix() + R"({"text":")";
  // Window offsets start immediately after the opening bracket.
  constexpr std::size_t window = 8192;
  const auto edge = (prefix.size() / window + 2) * window + 1;
  for (int i = -4; i <= 4; ++i) {
    auto pad = std::string(edge - prefix.size() + i, 'x');
    for (const auto* token : {"😃", "\\uD83D\\uDE03", "\\n", "\\\""}) {
      auto input = prefix + pad + token + "雪\"}]";
      Dom owned, borrowed;
      ASSERT_FALSE(hosq::detail::parse_value<NoJitReader>(
          owned, std::string_view(input)));
      ASSERT_FALSE(hosq::detail::parse_value<NoJitReader>(borrowed, input.data(),
                                                          input.size()));
      EXPECT_EQ(owned, borrowed);
    }
    for (const auto* tail :
         {"\xf0\x90\x80\"}]", "\xed\xa0\x80\"}]", "\\uD800\"}]", "\\q\"}]",
          "\x1f\"}]", R"(","\u0074ext":0}])", "]"}) {
      auto input = prefix + pad + tail;
      Dom owned, borrowed;
      auto a = hosq::detail::parse_value<StrictReader>(owned,
                                                       std::string_view(input));
      auto b = hosq::detail::parse_value<StrictReader>(borrowed, input.data(),
                                                       input.size());
      ASSERT_TRUE(a);
      EXPECT_EQ(a.code, b.code);
      EXPECT_EQ(a.offset, b.offset);
      EXPECT_EQ(a.detail, b.detail);
      EXPECT_EQ(a.path, b.path);
    }
  }
}

TEST(JsonDomDense, BorrowedMemberSeparators) {
  using namespace hosq;
  auto prefix = wide_prefix();
  prefix.insert(1, "\n  ");
  for (int width : {0, 7, 8, 9, 15, 16, 17, 32}) {
    const auto head = prefix + "{\n" + std::string(width, ' ') + "\"x\"";
    for (const auto* tail : {": 1}]", ":2}]", " \t:\r\n3}]", ":  4}]", ": \v1}]",
                             " 1}]", ": ", ":", ": 5,\"x\":6}]"}) {
      auto input = head + tail;
      Dom owned, borrowed;
      auto a =
          hosq::detail::parse_value<NoJitReader>(owned, std::string_view(input));
      auto b = hosq::detail::parse_value<NoJitReader>(borrowed, input.data(),
                                                      input.size());
      EXPECT_EQ(a.code, b.code);
      EXPECT_EQ(a.offset, b.offset);
      EXPECT_EQ(a.detail, b.detail);
      EXPECT_EQ(a.path, b.path);
      if (!a) EXPECT_EQ(owned, borrowed);
    }
  }
}

TEST(JsonDomDense, BorrowedRootCloserAndIncompleteChildren) {
  using namespace hosq;
  auto prefix = wide_prefix();
  prefix.insert(1, "\n  ");
  const auto repeated = std::string(R"({"s":")") + std::string(192, 'x') + "\"}";
  for (const auto& start :
       {prefix, "{\"a\":" + prefix.substr(0, prefix.size() - 1) + "],\"b\":"}) {
    const char close = start.front() == '[' ? ']' : '}';
    for (const auto* value : {"0", "true", "null", R"("a\nb")", "[]", "{}",
                              "[123.456789]", "[1,2,3,4]", "1e", "-", "[0",
                              "{\"x\":1", "[{}", "[1,2,", "[", "\"", "false,"}) {
      for (const auto* tail : {"", " \t\n\r", "x\n", "\v "}) {
        auto input = start + value + close + tail;
        auto original = input;
        Dom owned, borrowed;
        auto a = hosq::detail::parse_value<NoJitReader>(
            owned, std::string_view(original));
        auto b = hosq::detail::parse_value<NoJitReader>(borrowed, input.data(),
                                                        input.size());
        EXPECT_EQ(input, original);
        EXPECT_EQ(a.code, b.code);
        EXPECT_EQ(a.offset, b.offset);
        EXPECT_EQ(a.detail, b.detail);
        EXPECT_EQ(a.path, b.path);
        if (!a) EXPECT_EQ(owned, borrowed);
      }
    }
  }
  for (int n = 0; n < 17; ++n) {
    auto input =
        prefix + repeated + ",\n" + std::string(n, ' ') + repeated + "\n";
    Dom doc;
    EXPECT_TRUE(
        hosq::detail::parse_value<NoJitReader>(doc, input.data(), input.size()));
    input += "] \t\r\n";
    ASSERT_FALSE(
        hosq::detail::parse_value<NoJitReader>(doc, input.data(), input.size()));
    EXPECT_EQ(doc[161]["s"].as<DomKind::String>(), std::string(192, 'x'));
  }
}

TEST(JsonDomDense, DecimalPairBoundsAndFallback) {
  using namespace hosq;
  const auto prefix = "[" + std::string(1024, ' ');
  const std::string pair = "[-123.123456,-999.999999]";
  for (std::size_t n = 0; n <= pair.size(); ++n) {
    auto input = prefix + pair.substr(0, n);
    Dom owned, borrowed;
    auto a =
        hosq::detail::parse_value<NoJitReader>(owned, std::string_view(input));
    auto b = hosq::detail::parse_value<NoJitReader>(borrowed, input.data(),
                                                    input.size());
    ASSERT_TRUE(a) << n;
    EXPECT_EQ(a.code, b.code);
    EXPECT_EQ(a.offset, b.offset);
    EXPECT_EQ(a.path, b.path);
  }
  auto wire = prefix + pair + ",[1.25,2.5,3.75],[4.0,false],7]";
  Dom doc;
  ASSERT_FALSE(
      hosq::detail::parse_value<NoJitReader>(doc, wire.data(), wire.size()));
  EXPECT_EQ(doc[0][0].as<DomKind::Double>(), -123.123456);
  EXPECT_EQ(doc[0][1].as<DomKind::Double>(), -999.999999);
  EXPECT_EQ(doc[1][2].as<DomKind::Double>(), 3.75);
  EXPECT_EQ(doc[2][1].as<DomKind::Bool>(), false);
  EXPECT_EQ(doc[3].as<DomKind::Int64>(), 7);
}

TEST(JsonDomDense, BorrowedSmallRootCloser) {
  using namespace hosq;
  for (std::size_t width : {510, 511, 512, 513, 520, 1024}) {
    for (const auto* suffix :
         {"]", "1] \r\n", "[0,1,2,3]]", "true,{}]\t", "[123]", "[1.234567]",
          "\"abc]", "false,]", "{\"a\":1}", R"({"a":2,"\u0061":3}])"}) {
      auto input = "[" + std::string(width, ' ') + suffix;
      auto original = input;
      Dom owned, borrowed;
      auto a = hosq::detail::parse_value<NoJitReader>(
          owned, std::string_view(original));
      auto b = hosq::detail::parse_value<NoJitReader>(borrowed, input.data(),
                                                      input.size());
      EXPECT_EQ(input, original);
      EXPECT_EQ(a.code, b.code);
      EXPECT_EQ(a.offset, b.offset);
      EXPECT_EQ(a.detail, b.detail);
      EXPECT_EQ(a.path, b.path);
      if (!a) EXPECT_EQ(owned, borrowed);
    }
  }
}

TEST(JsonDomDense, UnindexedUtf8AndEscapedPairs) {
  using namespace hosq;
  for (int i = 0; i < 64; ++i) {
    const auto gap = std::string(i, 'x');
    const auto tail = std::string(140, 'y');
    const auto start = R"(["雪\")" + gap;
    auto input = start + R"(𐀀\\中\"\uD83D\uDE00)" + tail + R"(",1])";
    Dom doc;
    ASSERT_FALSE(
        hosq::detail::parse_value<NoJitReader>(doc, std::string_view(input)))
        << i;
    EXPECT_EQ(doc[0].as<DomKind::String>(), "雪\"" + gap + "𐀀\\中\"😀" + tail);
    EXPECT_EQ(doc[1].as<DomKind::Int64>(), 1);
    for (auto invalid : {"\xf0\x90\x80", "\xed\xa0\x80", "\x01", "\\q"}) {
      auto bad = start + invalid + tail + "\"]";
      Dom owned, borrowed;
      auto a =
          hosq::detail::parse_value<NoJitReader>(owned, std::string_view(bad));
      auto b = hosq::detail::parse_value<NoJitReader>(borrowed, bad.data(),
                                                      bad.size());
      ASSERT_TRUE(a) << i;
      EXPECT_EQ(a.code, b.code);
      EXPECT_EQ(a.offset, b.offset);
      EXPECT_EQ(a.path, b.path);
    }
  }
}

TEST(JsonDomDense, IndentedStringMapFallback) {
  using namespace hosq;
  std::string head = "{\n";
  for (int i = 0; i < 48; ++i) {
    head += "  \"k" + std::to_string(i) + "\": \"日本語\",\n";
  }
  Dom doc;
  auto input = head + R"(  "last": "終"})";
  ASSERT_FALSE(
      hosq::detail::parse_value<StrictReader>(doc, std::string_view(input)));
  EXPECT_EQ(doc["k47"].as<DomKind::String>(), "日本語");
  EXPECT_EQ(doc["last"].as<DomKind::String>(), "終");
  auto duplicate = head + R"(  "\u006b0": "終"})";
  EXPECT_EQ(
      hosq::detail::parse_value<StrictReader>(doc, std::string_view(duplicate))
          .code,
      ErrorCode::duplicate_member);
  auto invalid = head + "  \"last\": \"\xe8\x80x\"}";
  EXPECT_TRUE(
      hosq::detail::parse_value<NoJitReader>(doc, std::string_view(invalid)));
}

TEST(JsonDomDense, LongFractionsAndDecimalRunFallback) {
  using namespace hosq;
  const auto head = std::string("[\n  1.125,\n  -123.456789,\n  ");
  auto input = head + R"([0.9007199254740991,0.9007199254740992,
    0.9007199254740993,-0.0000009007199254740992,0.00000009007199254740992],
    false, 42])";
  Dom doc;
  ASSERT_FALSE(
      hosq::detail::parse_value<NoJitReader>(doc, std::string_view(input)));
  EXPECT_EQ(doc[0].as<DomKind::Double>(), 1.125);
  EXPECT_EQ(doc[1].as<DomKind::Double>(), -123.456789);
  EXPECT_EQ(doc[2][0].as<DomKind::Double>(), 0.9007199254740991);
  EXPECT_EQ(doc[2][1].as<DomKind::Double>(), 0.9007199254740992);
  EXPECT_EQ(doc[2][2].as<DomKind::Double>(), 0.9007199254740993);
  EXPECT_EQ(doc[2][3].as<DomKind::Double>(), -0.0000009007199254740992);
  EXPECT_EQ(doc[2][4].as<DomKind::Double>(), 0.00000009007199254740992);
  EXPECT_EQ(doc[3].as<DomKind::Bool>(), false);
  EXPECT_EQ(doc[4].as<DomKind::Int64>(), 42);
  for (auto suffix : {"]", "0.5,]", "1.0e-]", "\v1.0]", "-123.456789"}) {
    auto bad = head + suffix;
    EXPECT_TRUE(
        hosq::detail::parse_value<NoJitReader>(doc, std::string_view(bad)))
        << suffix;
  }
}

TEST(JsonDomDense, BranchingDocumentKeepsLinksAndDiagnostics) {
  using namespace hosq;
  std::string prefix = "[";
  for (unsigned i = 0; i < 2400; ++i) {
    prefix += R"({"n":[[true,{"a":-23}],[null,1.25]],"s":"東京\ntext"},)";
  }
  ASSERT_GT(prefix.size(), 65536u);
  Document<> doc;
  const auto input =
      prefix +
      R"( { "z" : [ {}, [], 18014398509481985, false ], "a":0, "\u0061":1 } ])";
  doc.assign(input);
  ASSERT_FALSE(parse<NoJitReader>(doc));
  const auto root = doc.view();
  EXPECT_EQ(root.size(), 2401u);
  EXPECT_EQ(root[2399]["n"][0][1]["a"].as<DomKind::Int64>(), -23);
  EXPECT_EQ(root[2399]["n"][1][1].as<DomKind::Double>(), 1.25);
  EXPECT_EQ(root[2399]["s"].as<DomKind::String>(), "東京\ntext");
  EXPECT_EQ(root[2400].size(), 3u);
  EXPECT_EQ(root[2400]["z"][2].as<DomKind::Int64>(), 18014398509481985LL);
  EXPECT_EQ(root[2400]["z"][3].as<DomKind::Bool>(), false);
  EXPECT_EQ(root[2400]["a"].as<DomKind::Int64>(), 0);
  doc.reset();
  doc.assign(input);
  EXPECT_EQ(parse<StrictReader>(doc).code, ErrorCode::duplicate_member);

  const auto numbers =
      prefix + R"([1234567,12345678,123456789012345,1234567890123456,
    -9223372036854775808,18446744073709551615,1234567890123456.5,12345678e-2]])";
  doc.reset();
  doc.assign(numbers);
  ASSERT_FALSE(parse<NoJitReader>(doc));
  const auto values = doc.view()[2400];
  EXPECT_EQ(values[0].as<DomKind::Int64>(), 1234567);
  EXPECT_EQ(values[1].as<DomKind::Int64>(), 12345678);
  EXPECT_EQ(values[2].as<DomKind::Int64>(), 123456789012345LL);
  EXPECT_EQ(values[3].as<DomKind::Int64>(), 1234567890123456LL);
  EXPECT_EQ(values[4].as<DomKind::Int64>(), -9223372036854775807LL - 1);
  EXPECT_EQ(values[5].as<DomKind::Uint64>(), 18446744073709551615ULL);
  EXPECT_EQ(values[6].as<DomKind::Double>(), 1234567890123456.5);
  EXPECT_EQ(values[7].as<DomKind::Double>(), 123456.78);

  for (auto tail : {R"({"x":[0,] }])", R"([false,01]])", "falsx]", "nall]",
                    "tRue]", R"({"x":1e-}])", R"({"x":"\uDC00"}])",
                    "[\"\xed\xa0\x80\"]]", "[true}]", "[],"}) {
    auto bad = prefix + tail;
    doc.reset();
    doc.assign(bad);
    const auto error = parse<NoJitReader>(doc);
    ASSERT_TRUE(error);
    Dom reference;
    const auto other = hosq::detail::parse_value<NoJitReader>(
        reference, bad.data(), bad.size());
    EXPECT_EQ(error.code, other.code);
    EXPECT_EQ(error.offset, other.offset);
    EXPECT_EQ(error.detail, other.detail);
    EXPECT_EQ(error.path, other.path);
  }
}

}  // namespace
