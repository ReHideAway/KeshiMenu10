#define KESHIMENU10_HOOK_EXPORTS
#include "hook.h"

#include <tlhelp32.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../common/blocklist.h"

#pragma data_seg(".shared")
volatile LONG g_reloadGeneration = 0;
#pragma data_seg()
#pragma comment(linker, "/SECTION:.shared,RWS")

namespace {

HINSTANCE g_hInstance = nullptr;
SRWLOCK g_stateLock = SRWLOCK_INIT;
BlockListState g_blockList;
std::unordered_set<HMENU> g_managedSubMenus;
bool g_initialized = false;
LONG g_lastReloadGeneration = 0;

struct HookEntry {
    HHOOK hook = nullptr;
    DWORD ownerPid = 0;
    FILETIME creationTime{};
    bool hasCreationTime = false;
};

// Active WH_CALLWNDPROC hooks keyed by Explorer thread ID (accessed from host EXE thread).
std::unordered_map<DWORD, HookEntry> g_hooks;

struct SrwExclusiveGuard {
    SRWLOCK* lock;
    explicit SrwExclusiveGuard(SRWLOCK* l) : lock(l) { AcquireSRWLockExclusive(lock); }
    ~SrwExclusiveGuard() { ReleaseSRWLockExclusive(lock); }
    SrwExclusiveGuard(const SrwExclusiveGuard&) = delete;
    SrwExclusiveGuard& operator=(const SrwExclusiveGuard&) = delete;
};

struct CapturedMenuItem {
    MENUITEMINFOW info{};
    std::wstring text;
};

void CleanupStaleManagedSubMenus()
{
    for (auto it = g_managedSubMenus.begin(); it != g_managedSubMenus.end();) {
        if (!IsMenu(*it)) {
            it = g_managedSubMenus.erase(it);
        } else {
            ++it;
        }
    }
}

bool IsSeparator(HMENU hMenu, int index)
{
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_FTYPE;
    if (!GetMenuItemInfoW(hMenu, index, TRUE, &mii)) {
        return false;
    }
    return (mii.fType & MFT_SEPARATOR) != 0;
}

void CleanupSeparators(HMENU hMenu)
{
    if (!hMenu) {
        return;
    }

    int count = GetMenuItemCount(hMenu);
    for (int i = count - 1; i > 0; --i) {
        if (IsSeparator(hMenu, i) && IsSeparator(hMenu, i - 1)) {
            DeleteMenu(hMenu, static_cast<UINT>(i), MF_BYPOSITION);
        }
    }

    count = GetMenuItemCount(hMenu);
    if (count > 0 && IsSeparator(hMenu, count - 1)) {
        DeleteMenu(hMenu, static_cast<UINT>(count - 1), MF_BYPOSITION);
    }

    count = GetMenuItemCount(hMenu);
    if (count > 0 && IsSeparator(hMenu, 0)) {
        DeleteMenu(hMenu, 0, MF_BYPOSITION);
    }
}

HMENU FindExistingSubMenu(HMENU hMenu, const std::wstring& title)
{
    int count = GetMenuItemCount(hMenu);
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_STRING | MIIM_FTYPE | MIIM_SUBMENU;
        wchar_t buf[1024] = {};
        mii.dwTypeData = buf;
        mii.cch = static_cast<UINT>(_countof(buf));
        if (!GetMenuItemInfoW(hMenu, i, TRUE, &mii)) {
            continue;
        }
        if ((mii.fType & MFT_SEPARATOR) != 0 || !mii.hSubMenu) {
            continue;
        }
        if (title == buf) {
            g_managedSubMenus.insert(mii.hSubMenu);
            return mii.hSubMenu;
        }
    }
    return nullptr;
}

HMENU CreateSubMenuAt(HMENU hMenu, const std::wstring& title, UINT insertPos)
{
    HMENU hSub = CreatePopupMenu();
    if (!hSub) {
        return nullptr;
    }

    std::wstring mutableTitle = title;
    MENUITEMINFOW newItem{};
    newItem.cbSize = sizeof(newItem);
    newItem.fMask = MIIM_STRING | MIIM_SUBMENU;
    newItem.hSubMenu = hSub;
    newItem.dwTypeData = &mutableTitle[0];
    newItem.cch = static_cast<UINT>(mutableTitle.size());

    if (!InsertMenuItemW(hMenu, insertPos, TRUE, &newItem)) {
        DestroyMenu(hSub);
        return nullptr;
    }

    g_managedSubMenus.insert(hSub);
    return hSub;
}

void FilterMenu(
    HMENU hMenu,
    const std::vector<BlockRule>& rules,
    const std::vector<SubMenuPosition>& menuPositions)
{
    if (!hMenu || rules.empty()) {
        return;
    }

    std::vector<std::wstring> targetOrder;
    std::unordered_map<std::wstring, std::vector<CapturedMenuItem>> pendingMoves;

    const int count = GetMenuItemCount(hMenu);
    for (int i = count - 1; i >= 0; --i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_ID | MIIM_STRING | MIIM_FTYPE | MIIM_STATE |
                    MIIM_SUBMENU | MIIM_DATA | MIIM_BITMAP | MIIM_CHECKMARKS;
        wchar_t buf[1024] = {};
        mii.dwTypeData = buf;
        mii.cch = static_cast<UINT>(_countof(buf));

        if (!GetMenuItemInfoW(hMenu, i, TRUE, &mii)) {
            continue;
        }
        if ((mii.fType & MFT_SEPARATOR) != 0) {
            continue;
        }

        const BlockRule* rule = FindMatchingRule(rules, buf);
        if (rule) {
            if (rule->menu.empty()) {
                DeleteMenu(hMenu, static_cast<UINT>(i), MF_BYPOSITION);
                continue;
            }

            // Avoid nesting a submenu into itself.
            if (mii.hSubMenu && rule->menu == buf) {
                continue;
            }

            CapturedMenuItem captured;
            captured.info = mii;
            captured.text = buf;

            if (RemoveMenu(hMenu, static_cast<UINT>(i), MF_BYPOSITION)) {
                if (pendingMoves.find(rule->menu) == pendingMoves.end()) {
                    targetOrder.push_back(rule->menu);
                }
                pendingMoves[rule->menu].push_back(std::move(captured));
            }
            continue;
        }

        if (mii.hSubMenu && g_managedSubMenus.count(mii.hSubMenu) == 0) {
            FilterMenu(mii.hSubMenu, rules, menuPositions);
        }
    }

    CleanupSeparators(hMenu);

    struct PlannedSubMenu {
        std::wstring title;
        int targetPos = 0;
        size_t configOrder = 0;
        size_t menuOrder = 0;
    };

    const int baseCount = GetMenuItemCount(hMenu);
    std::vector<PlannedSubMenu> newSubMenus;
    std::unordered_map<std::wstring, HMENU> resolvedSubMenus;

    size_t menuOrder = 0;
    for (auto tIt = targetOrder.rbegin(); tIt != targetOrder.rend(); ++tIt, ++menuOrder) {
        HMENU existing = FindExistingSubMenu(hMenu, *tIt);
        if (existing) {
            resolvedSubMenus[*tIt] = existing;
            continue;
        }

        bool hasPos = false;
        int posValue = 0;
        size_t cfgIdx = menuPositions.size();
        for (size_t k = 0; k < menuPositions.size(); ++k) {
            if (menuPositions[k].name == *tIt) {
                hasPos = true;
                posValue = menuPositions[k].position;
                cfgIdx = k;
                break;
            }
        }

        newSubMenus.push_back({
            *tIt,
            ResolveSubMenuInsertPosition(baseCount, hasPos, posValue),
            cfgIdx,
            menuOrder});
    }

    std::stable_sort(
        newSubMenus.begin(),
        newSubMenus.end(),
        [](const PlannedSubMenu& a, const PlannedSubMenu& b) {
            if (a.targetPos != b.targetPos) {
                return a.targetPos < b.targetPos;
            }
            if (a.configOrder != b.configOrder) {
                return a.configOrder < b.configOrder;
            }
            return a.menuOrder < b.menuOrder;
        });

    int insertedCount = 0;
    for (const auto& plan : newSubMenus) {
        const UINT insertPos = static_cast<UINT>(plan.targetPos + insertedCount);
        HMENU created = CreateSubMenuAt(hMenu, plan.title, insertPos);
        if (created) {
            resolvedSubMenus[plan.title] = created;
            ++insertedCount;
        }
    }

    // Reverse item vectors to preserve original menu order inside each submenu.
    for (auto tIt = targetOrder.rbegin(); tIt != targetOrder.rend(); ++tIt) {
        auto subIt = resolvedSubMenus.find(*tIt);
        if (subIt == resolvedSubMenus.end() || !subIt->second) {
            continue;
        }
        HMENU targetSubMenu = subIt->second;
        auto& items = pendingMoves[*tIt];

        for (auto it = items.rbegin(); it != items.rend(); ++it) {
            it->info.cbSize = sizeof(MENUITEMINFOW);
            it->info.fMask = MIIM_ID | MIIM_STRING | MIIM_FTYPE | MIIM_STATE |
                             MIIM_DATA | MIIM_BITMAP | MIIM_CHECKMARKS;
            if (it->info.hSubMenu) {
                it->info.fMask |= MIIM_SUBMENU;
            }
            it->info.dwTypeData = it->text.empty() ? nullptr : &it->text[0];
            it->info.cch = static_cast<UINT>(it->text.size());

            InsertMenuItemW(
                targetSubMenu,
                static_cast<UINT>(GetMenuItemCount(targetSubMenu)),
                TRUE,
                &it->info);
        }
    }
}

void HandleInitMenuPopup(HMENU hMenu)
{
    SrwExclusiveGuard lock(&g_stateLock);

    if (!g_initialized) {
        InitBlockListPath(g_blockList, g_hInstance);
        g_initialized = true;
    }

    CleanupStaleManagedSubMenus();
    if (g_managedSubMenus.count(hMenu) != 0) {
        return;
    }

    const LONG gen = InterlockedCompareExchange(&g_reloadGeneration, 0, 0);
    const bool forceReload = (gen != g_lastReloadGeneration);
    g_lastReloadGeneration = gen;

    ReloadBlockList(g_blockList, forceReload);
    if (g_blockList.rules.empty()) {
        return;
    }

    FilterMenu(hMenu, g_blockList.rules, g_blockList.menuPositions);
}

LRESULT CALLBACK CallWndProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION) {
        const auto* cwp = reinterpret_cast<const CWPSTRUCT*>(lParam);
        if (cwp->message == WM_INITMENUPOPUP && HIWORD(cwp->lParam) == 0) {
            HMENU hMenu = reinterpret_cast<HMENU>(cwp->wParam);
            if (hMenu && IsMenu(hMenu)) {
                HandleInitMenuPopup(hMenu);
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

bool GetExplorerPids(std::unordered_set<DWORD>& pids)
{
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return false;
    }

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(hSnap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"explorer.exe") == 0) {
                pids.insert(pe.th32ProcessID);
            }
        } while (Process32NextW(hSnap, &pe));
    }

    CloseHandle(hSnap);
    return true;
}

bool TryGetThreadCreationTime(DWORD tid, FILETIME& outCreationTime)
{
    HANDLE hThread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, tid);
    if (!hThread) {
        return false;
    }

    FILETIME exitTime{};
    FILETIME kernelTime{};
    FILETIME userTime{};
    const BOOL ok = GetThreadTimes(hThread, &outCreationTime, &exitTime, &kernelTime, &userTime);
    CloseHandle(hThread);
    return ok != FALSE;
}

void SyncHooks()
{
    std::unordered_set<DWORD> explorerPids;
    if (!GetExplorerPids(explorerPids)) {
        return;
    }

    std::unordered_map<DWORD, DWORD> liveThreads;
    HANDLE hTSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (hTSnap == INVALID_HANDLE_VALUE) {
        return;
    }

    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(hTSnap, &te)) {
        do {
            if (explorerPids.count(te.th32OwnerProcessID) != 0) {
                liveThreads[te.th32ThreadID] = te.th32OwnerProcessID;
            }
        } while (Thread32Next(hTSnap, &te));
    }
    CloseHandle(hTSnap);

    for (auto it = g_hooks.begin(); it != g_hooks.end();) {
        if (liveThreads.count(it->first) == 0) {
            UnhookWindowsHookEx(it->second.hook);
            it = g_hooks.erase(it);
        } else {
            ++it;
        }
    }

    for (const auto& kv : liveThreads) {
        const DWORD tid = kv.first;
        const DWORD ownerPid = kv.second;

        // Query creation time before installing the hook so a concurrent TID reuse
        // fails safe (mismatch triggers re-hooking on the next SyncHooks call).
        FILETIME creationTime{};
        const bool hasCreationTime = TryGetThreadCreationTime(tid, creationTime);

        auto it = g_hooks.find(tid);
        if (it != g_hooks.end()) {
            const HookEntry& existing = it->second;
            const bool sameThread =
                existing.ownerPid == ownerPid &&
                existing.hasCreationTime &&
                hasCreationTime &&
                CompareFileTime(&existing.creationTime, &creationTime) == 0;
            if (sameThread) {
                continue;
            }
            UnhookWindowsHookEx(existing.hook);
            g_hooks.erase(it);
        }

        HHOOK h = SetWindowsHookExW(WH_CALLWNDPROC, CallWndProc, g_hInstance, tid);
        if (h) {
            g_hooks[tid] = {h, ownerPid, creationTime, hasCreationTime};
        }
    }
}

} // namespace

extern "C" KESHIMENU10_HOOK_API BOOL InstallHook()
{
    SyncHooks();
    return g_hooks.empty() ? FALSE : TRUE;
}

extern "C" KESHIMENU10_HOOK_API void UninstallHook()
{
    for (auto& kv : g_hooks) {
        UnhookWindowsHookEx(kv.second.hook);
    }
    g_hooks.clear();
}

extern "C" KESHIMENU10_HOOK_API void ReInstallHook()
{
    SyncHooks();
}

extern "C" KESHIMENU10_HOOK_API void ForceReload()
{
    InterlockedIncrement(&g_reloadGeneration);
    UninstallHook();
    SyncHooks();
}

extern "C" KESHIMENU10_HOOK_API BOOL GetBlockListPath(wchar_t* outPath, DWORD outCch)
{
    if (!outPath || outCch == 0) {
        return FALSE;
    }
    BlockListState state;
    InitBlockListPath(state, g_hInstance);
    if (state.filePath.size() + 1 > outCch) {
        return FALSE;
    }
    wmemcpy(outPath, state.filePath.c_str(), state.filePath.size() + 1);
    return TRUE;
}

BOOL APIENTRY DllMain(HINSTANCE hInstance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInstance = hInstance;
        DisableThreadLibraryCalls(hInstance);
    }
    return TRUE;
}
