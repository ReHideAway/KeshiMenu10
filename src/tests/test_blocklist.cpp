#include "../common/blocklist.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "CHECK failed at line %d: %s\n", __LINE__, #cond); \
            std::exit(1);                                                         \
        }                                                                         \
    } while (0)

static void TestMatchWildcard()
{
    CHECK(MatchWildcard(L"", L""));
    CHECK(MatchWildcard(L"", L"*"));
    CHECK(MatchWildcard(L"abc", L"*"));
    CHECK(MatchWildcard(L"abc", L"abc"));
    CHECK(!MatchWildcard(L"abc", L"ab"));
    CHECK(!MatchWildcard(L"ab", L"abc"));

    // Prefix, suffix, middle, and multi-wildcard.
    CHECK(MatchWildcard(L"MD5値をコピー(&M)", L"MD5*"));
    CHECK(MatchWildcard(L"MD5値をコピー(&M)", L"*コピー(&M)"));
    CHECK(MatchWildcard(L"MD5値をコピー(&M)", L"MD5*(&M)"));
    CHECK(MatchWildcard(L"MD5値をコピー(&M)", L"*値を*"));

    // '?' is treated as a literal character (only '*' is wildcard).
    CHECK(MatchWildcard(L"a?c", L"a?c"));
    CHECK(!MatchWildcard(L"abc", L"a?c"));

    // Worst-case backtracking pattern should finish quickly and return false.
    CHECK(!MatchWildcard(L"aaaaaaaaaaaaaaaaaaaaaaaaaaaa", L"*a*a*a*a*a*a*b"));
    CHECK(MatchWildcard(L"aaaaaaaaaaaaaaaaaaaaaaaaaaaab", L"*a*a*a*a*a*a*b"));
}

static void TestMatchesRuleText()
{
    // Substring match when '*' is absent.
    CHECK(MatchesRuleText(L"MD5値をコピー(&M)", L"コピー"));
    CHECK(!MatchesRuleText(L"MD5値をコピー(&M)", L"SHA256"));

    // Full wildcard match when '*' is present.
    CHECK(MatchesRuleText(L"送る(&N)", L"送る*"));
    CHECK(!MatchesRuleText(L"7-Zip > 送る(&N)", L"送る*"));
    CHECK(MatchesRuleText(L"7-Zip > 送る(&N)", L"*送る*"));
}

static void TestParseBlockListJson()
{
    std::vector<BlockRule> rules;

    // Valid JSON with UTF-8 BOM, empty menu, omitted menu, named menu, empty text, unknown keys.
    const char* jsonWithBom =
        "\xEF\xBB\xBF"
        "{\n"
        "  \"blocklist\": [\n"
        "    { \"text\": \"MD5値をコピー(&M)\", \"menu\": \"\", \"extra\": 123 },\n"
        "    { \"text\": \"送る(&N)\", \"menu\": \"その他\" },\n"
        "    { \"text\": \"*印刷*\" },\n"
        "    { \"text\": \"\", \"menu\": \"ignored\" },\n"
        "    { \"menu\": \"missing_text\" }\n"
        "  ]\n"
        "}";

    CHECK(ParseBlockListJson(jsonWithBom, std::strlen(jsonWithBom), rules));
    CHECK(rules.size() == 3);
    CHECK(rules[0].text == L"MD5値をコピー(&M)" && rules[0].menu.empty());
    CHECK(rules[1].text == L"送る(&N)" && rules[1].menu == L"その他");
    CHECK(rules[2].text == L"*印刷*" && rules[2].menu.empty());

    // Invalid JSON clears output and returns false.
    const char* badJson = "{ invalid json";
    CHECK(!ParseBlockListJson(badJson, std::strlen(badJson), rules));
    CHECK(rules.empty());

    // FindMatchingRule returns first match.
    const char* multiJson =
        "{\"blocklist\":[{\"text\":\"送る\",\"menu\":\"A\"},{\"text\":\"*送る*\",\"menu\":\"B\"}]}";
    CHECK(ParseBlockListJson(multiJson, std::strlen(multiJson), rules));
    const BlockRule* matched = FindMatchingRule(rules, L"送る(&N)");
    CHECK(matched != nullptr && matched->menu == L"A");

    // Menus position object parsing (preserves order, ignores non-integers).
    std::vector<SubMenuPosition> menuPositions;
    const char* menusJson =
        "{\n"
        "  \"menus\": { \"その他\": 100, \"ツール\": -1, \"無効\": \"str\" },\n"
        "  \"blocklist\": [{ \"text\": \"送る\", \"menu\": \"その他\" }]\n"
        "}";
    CHECK(ParseBlockListJson(menusJson, std::strlen(menusJson), rules, &menuPositions));
    CHECK(menuPositions.size() == 2);
    CHECK(menuPositions[0].name == L"その他" && menuPositions[0].position == 100);
    CHECK(menuPositions[1].name == L"ツール" && menuPositions[1].position == -1);
}

static void TestResolveSubMenuInsertPosition()
{
    CHECK(ResolveSubMenuInsertPosition(4, false, 0) == 4);
    CHECK(ResolveSubMenuInsertPosition(4, true, 0) == 0);
    CHECK(ResolveSubMenuInsertPosition(4, true, 1) == 1);
    CHECK(ResolveSubMenuInsertPosition(4, true, 100) == 4);
    CHECK(ResolveSubMenuInsertPosition(4, true, -1) == 3);
    CHECK(ResolveSubMenuInsertPosition(4, true, -4) == 0);
    CHECK(ResolveSubMenuInsertPosition(4, true, -10) == 0);
    CHECK(ResolveSubMenuInsertPosition(0, true, 1) == 0);
}

int main()
{
    TestMatchWildcard();
    TestMatchesRuleText();
    TestParseBlockListJson();
    TestResolveSubMenuInsertPosition();
    return 0;
}
