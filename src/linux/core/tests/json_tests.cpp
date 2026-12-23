#include <gtest/gtest.h>

#include <clocale>
#include <cmath>
#include <optional>
#include <string>

#include "comma_language.h"
#include "json.h"

namespace kannu {
namespace {

std::optional<double> read(const std::string& text) {
    const auto value = json::parse(text);
    if (!value || !value->number()) return std::nullopt;
    return *value->number();
}

void expectNumbersWithAPoint() {
    EXPECT_EQ(read("60.169856"), 60.169856);
    EXPECT_EQ(read("-0.000001"), -0.000001);
    EXPECT_EQ(read("1.5e2"), 150);
    EXPECT_EQ(read("1766480000"), 1766480000);
}

TEST(Json, numbersHaveAPoint) { expectNumbersWithAPoint(); }

TEST(Json, numbersHaveAPointWhereTheLanguageHasAComma) {
    const test::CommaLanguage language;
    if (!language.isSet())
        GTEST_SKIP() << "this system has no language that writes a decimal comma";
    ASSERT_STREQ(std::localeconv()->decimal_point, ",");
    expectNumbersWithAPoint();
}

TEST(Json, onlyJsonNumbersAreRead) {
    for (const char* text : {"60,169856", ".5", "5.", "+5", "01", "-", "0x10", "1e", "inf", "nan"})
        EXPECT_FALSE(json::parse(text)) << text;
    EXPECT_EQ(read("1e999"), INFINITY);
    EXPECT_EQ(read("1e-999"), INFINITY);
}

TEST(Json, thirtyTwoLevelsAreRead) {
    const auto lists = [](int count) {
        return std::string(count, '[') + "1" + std::string(count, ']');
    };
    EXPECT_TRUE(json::parse(lists(32)));
    EXPECT_FALSE(json::parse(lists(33)));
    EXPECT_TRUE(json::parse(std::string(32, '[') + "{}" + std::string(32, ']')));
    EXPECT_FALSE(json::parse(std::string(32, '[') + "{\"a\":1}" + std::string(32, ']')));
}

}  // namespace
}  // namespace kannu
