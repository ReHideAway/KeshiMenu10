#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <cstddef>
#include <string>
#include <vector>

struct BlockRule {
    std::wstring text;
    std::wstring menu;
};

struct SubMenuPosition {
    std::wstring name;
    int position = 0;
};

struct BlockListState {
    std::wstring filePath;
    FILETIME lastWriteTime{};
    bool hasLoaded = false;
    std::vector<BlockRule> rules;
    std::vector<SubMenuPosition> menuPositions;
};

// Non-recursive wildcard match supporting '*' only ('?' is literal).
bool MatchWildcard(const wchar_t* text, const wchar_t* pattern);

// Matches with wildcard full-match if pattern contains '*', otherwise substring match.
bool MatchesRuleText(const wchar_t* menuText, const std::wstring& pattern);

// Returns the first matching rule in rules, or nullptr if none matches.
const BlockRule* FindMatchingRule(const std::vector<BlockRule>& rules, const wchar_t* menuText);

// Parses UTF-8 JSON (BOM optional) into outRules and optional outMenuPositions.
bool ParseBlockListJson(
    const char* data,
    size_t len,
    std::vector<BlockRule>& outRules,
    std::vector<SubMenuPosition>* outMenuPositions = nullptr);

// Initializes state.filePath to blocklist.json next to the given module (or current exe if null).
void InitBlockListPath(BlockListState& state, HMODULE hModule = nullptr);

// Reloads blocklist.json when force is true or ftLastWriteTime changed.
bool ReloadBlockList(BlockListState& state, bool force);

// Resolves submenu insert index (negative counts from end) clamped to [0, itemCount].
inline int ResolveSubMenuInsertPosition(int itemCount, bool hasPosition, int position)
{
    if (itemCount <= 0) {
        return 0;
    }
    if (!hasPosition) {
        return itemCount;
    }
    const int resolved = (position < 0) ? (itemCount + position) : position;
    if (resolved < 0) {
        return 0;
    }
    if (resolved > itemCount) {
        return itemCount;
    }
    return resolved;
}
