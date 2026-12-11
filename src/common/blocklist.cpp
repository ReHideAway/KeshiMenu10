#include "blocklist.h"
#include "yyjson.h"

#include <climits>
#include <cstdio>
#include <cwchar>

namespace {

constexpr DWORD kMaxBlockListFileBytes = 16u * 1024u * 1024u;

std::wstring Utf8ToWide(const char* src, size_t len)
{
    if (!src || len == 0) {
        return L"";
    }
    int needed = MultiByteToWideChar(CP_UTF8, 0, src, static_cast<int>(len), nullptr, 0);
    if (needed <= 0) {
        return L"";
    }
    std::wstring dst(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, src, static_cast<int>(len), &dst[0], needed);
    return dst;
}

} // namespace

bool MatchWildcard(const wchar_t* text, const wchar_t* pattern)
{
    if (!text || !pattern) {
        return false;
    }

    const wchar_t* starP = nullptr;
    const wchar_t* starS = nullptr;

    while (*text) {
        if (*pattern == L'*') {
            starP = pattern++;
            starS = text;
        } else if (*pattern == *text) {
            ++pattern;
            ++text;
        } else if (starP) {
            pattern = starP + 1;
            text = ++starS;
        } else {
            return false;
        }
    }

    while (*pattern == L'*') {
        ++pattern;
    }
    return *pattern == L'\0';
}

bool MatchesRuleText(const wchar_t* menuText, const std::wstring& pattern)
{
    if (!menuText || pattern.empty()) {
        return false;
    }
    if (pattern.find(L'*') != std::wstring::npos) {
        return MatchWildcard(menuText, pattern.c_str());
    }
    return wcsstr(menuText, pattern.c_str()) != nullptr;
}

const BlockRule* FindMatchingRule(const std::vector<BlockRule>& rules, const wchar_t* menuText)
{
    if (!menuText) {
        return nullptr;
    }
    for (const auto& rule : rules) {
        if (MatchesRuleText(menuText, rule.text)) {
            return &rule;
        }
    }
    return nullptr;
}

bool ParseBlockListJson(
    const char* data,
    size_t len,
    std::vector<BlockRule>& outRules,
    std::vector<SubMenuPosition>* outMenuPositions)
{
    outRules.clear();
    if (outMenuPositions) {
        outMenuPositions->clear();
    }
    if (!data || len == 0) {
        return false;
    }

    // Skip UTF-8 BOM if present.
    if (len >= 3 &&
        static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB &&
        static_cast<unsigned char>(data[2]) == 0xBF) {
        data += 3;
        len -= 3;
    }

    yyjson_doc* doc = yyjson_read(
        data,
        len,
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS);
    if (!doc) {
        return false;
    }

    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        return false;
    }

    yyjson_val* list = yyjson_obj_get(root, "blocklist");
    if (!yyjson_is_arr(list)) {
        yyjson_doc_free(doc);
        return false;
    }

    size_t idx = 0;
    size_t max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(list, idx, max, item) {
        if (!yyjson_is_obj(item)) {
            continue;
        }
        yyjson_val* textVal = yyjson_obj_get(item, "text");
        if (!yyjson_is_str(textVal)) {
            continue;
        }
        const char* textPtr = yyjson_get_str(textVal);
        size_t textLen = yyjson_get_len(textVal);
        if (!textPtr || textLen == 0) {
            continue;
        }

        BlockRule rule;
        rule.text = Utf8ToWide(textPtr, textLen);
        if (rule.text.empty()) {
            continue;
        }

        yyjson_val* menuVal = yyjson_obj_get(item, "menu");
        if (yyjson_is_str(menuVal)) {
            const char* menuPtr = yyjson_get_str(menuVal);
            size_t menuLen = yyjson_get_len(menuVal);
            if (menuPtr && menuLen > 0) {
                rule.menu = Utf8ToWide(menuPtr, menuLen);
            }
        }

        outRules.push_back(std::move(rule));
    }

    if (outMenuPositions) {
        yyjson_val* menus = yyjson_obj_get(root, "menus");
        if (yyjson_is_obj(menus)) {
            size_t mIdx = 0;
            size_t mMax = 0;
            yyjson_val* key = nullptr;
            yyjson_val* val = nullptr;
            yyjson_obj_foreach(menus, mIdx, mMax, key, val) {
                if (!yyjson_is_str(key) || !yyjson_is_int(val)) {
                    continue;
                }
                const char* keyPtr = yyjson_get_str(key);
                size_t keyLen = yyjson_get_len(key);
                if (!keyPtr || keyLen == 0) {
                    continue;
                }
                std::wstring name = Utf8ToWide(keyPtr, keyLen);
                if (name.empty()) {
                    continue;
                }
                int64_t rawPos = yyjson_get_sint(val);
                int pos = 0;
                if (rawPos > INT_MAX) {
                    pos = INT_MAX;
                } else if (rawPos < INT_MIN) {
                    pos = INT_MIN;
                } else {
                    pos = static_cast<int>(rawPos);
                }
                outMenuPositions->push_back({std::move(name), pos});
            }
        }
    }

    yyjson_doc_free(doc);
    return true;
}

void InitBlockListPath(BlockListState& state, HMODULE hModule)
{
    wchar_t modulePath[MAX_PATH] = {};
    DWORD pathLen = GetModuleFileNameW(hModule, modulePath, MAX_PATH);
    if (pathLen == 0 || pathLen >= MAX_PATH) {
        state.filePath = L"blocklist.json";
        return;
    }

    wchar_t* slash = wcsrchr(modulePath, L'\\');
    if (slash) {
        *(slash + 1) = L'\0';
    }
    state.filePath = std::wstring(modulePath) + L"blocklist.json";
}

bool ReloadBlockList(BlockListState& state, bool force)
{
    if (state.filePath.empty()) {
        InitBlockListPath(state);
    }

    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(state.filePath.c_str(), GetFileExInfoStandard, &fad)) {
        state.rules.clear();
        state.menuPositions.clear();
        state.hasLoaded = false;
        state.lastWriteTime = {};
        return false;
    }

    if (!force && state.hasLoaded && CompareFileTime(&state.lastWriteTime, &fad.ftLastWriteTime) == 0) {
        return true;
    }

    if (fad.nFileSizeHigh != 0 || fad.nFileSizeLow > kMaxBlockListFileBytes) {
        return false;
    }

    FILE* fp = nullptr;
    if (_wfopen_s(&fp, state.filePath.c_str(), L"rb") != 0 || !fp) {
        return false;
    }

    std::string buffer(fad.nFileSizeLow, '\0');
    size_t readBytes = 0;
    if (fad.nFileSizeLow > 0) {
        readBytes = std::fread(&buffer[0], 1, fad.nFileSizeLow, fp);
    }
    std::fclose(fp);
    buffer.resize(readBytes);

    std::vector<BlockRule> parsed;
    std::vector<SubMenuPosition> parsedMenus;
    if (!ParseBlockListJson(buffer.data(), buffer.size(), parsed, &parsedMenus)) {
        state.rules.clear();
        state.menuPositions.clear();
        state.hasLoaded = false;
        state.lastWriteTime = fad.ftLastWriteTime;
        return false;
    }

    state.rules = std::move(parsed);
    state.menuPositions = std::move(parsedMenus);
    state.hasLoaded = true;
    state.lastWriteTime = fad.ftLastWriteTime;
    return true;
}
