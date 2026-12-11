#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>

#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <string>

namespace {

HWINEVENTHOOK g_eventHook = nullptr;
FILE* g_logFile = nullptr;

BOOL WINAPI CtrlHandler(DWORD ctrlType)
{
    if (ctrlType == CTRL_C_EVENT ||
        ctrlType == CTRL_BREAK_EVENT ||
        ctrlType == CTRL_CLOSE_EVENT) {
        if (g_eventHook) {
            UnhookWinEvent(g_eventHook);
            g_eventHook = nullptr;
        }
        if (g_logFile) {
            std::fclose(g_logFile);
            g_logFile = nullptr;
        }
        ExitProcess(0);
    }
    return FALSE;
}

void DumpMenu(HMENU hMenu, int depth = 0)
{
    if (!hMenu) {
        return;
    }

    const int count = GetMenuItemCount(hMenu);
    if (count <= 0) {
        return;
    }

    const std::wstring indent(static_cast<size_t>(depth) * 2, L' ');

    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_ID | MIIM_STRING | MIIM_STATE | MIIM_FTYPE | MIIM_SUBMENU;

        wchar_t buf[1024] = {};
        mii.dwTypeData = buf;
        mii.cch = static_cast<UINT>(_countof(buf));

        if (!GetMenuItemInfoW(hMenu, i, TRUE, &mii)) {
            continue;
        }

        if (mii.fType & MFT_SEPARATOR) {
            wprintf(L"%ls[%02d] -------- (separator)\n", indent.c_str(), i);
            if (g_logFile) {
                fwprintf(g_logFile, L"%ls[%02d] -------- (separator)\n", indent.c_str(), i);
            }
            continue;
        }

        std::wstring stateStr;
        if (mii.fState & MFS_GRAYED) {
            stateStr += L"GRAYED ";
        }
        if (mii.fState & MFS_CHECKED) {
            stateStr += L"CHECKED ";
        }
        if (mii.fState & MFS_DEFAULT) {
            stateStr += L"DEFAULT ";
        }

        wprintf(
            L"%ls[%02d] ID=%-6u \"%ls\" %ls%ls\n",
            indent.c_str(),
            i,
            mii.wID,
            buf,
            stateStr.empty() ? L"" : L"[",
            stateStr.empty() ? L"" : (stateStr + L"]").c_str());

        if (g_logFile) {
            fwprintf(
                g_logFile,
                L"%ls[%02d] ID=%-6u \"%ls\" %ls%ls\n",
                indent.c_str(),
                i,
                mii.wID,
                buf,
                stateStr.empty() ? L"" : L"[",
                stateStr.empty() ? L"" : (stateStr + L"]").c_str());
        }

        if (mii.hSubMenu) {
            wprintf(L"%ls  >> SubMenu:\n", indent.c_str());
            if (g_logFile) {
                fwprintf(g_logFile, L"%ls  >> SubMenu:\n", indent.c_str());
            }
            DumpMenu(mii.hSubMenu, depth + 1);
        }
    }
}

void CALLBACK WinEventProc(
    HWINEVENTHOOK /*hWinEventHook*/,
    DWORD event,
    HWND hwnd,
    LONG /*idObject*/,
    LONG /*idChild*/,
    DWORD /*dwEventThread*/,
    DWORD /*dwmsEventTime*/)
{
    if (event != EVENT_SYSTEM_MENUPOPUPSTART) {
        return;
    }

    HMENU hMenu = reinterpret_cast<HMENU>(SendMessageW(hwnd, MN_GETHMENU, 0, 0));
    if (!hMenu) {
        return;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);

    wchar_t winClass[256] = {};
    GetClassNameW(hwnd, winClass, static_cast<int>(_countof(winClass)));

    wchar_t winTitle[256] = {};
    GetWindowTextW(hwnd, winTitle, static_cast<int>(_countof(winTitle)));

    const int itemCount = GetMenuItemCount(hMenu);

    wprintf(L"\n========================================\n");
    wprintf(L"[Context Menu Detected]\n");
    wprintf(L"  HWND      : 0x%p\n", static_cast<void*>(hwnd));
    wprintf(L"  PID       : %lu\n", pid);
    wprintf(L"  WinClass  : %ls\n", winClass);
    wprintf(L"  WinTitle  : %ls\n", winTitle);
    wprintf(L"  HMENU     : 0x%p\n", static_cast<void*>(hMenu));
    wprintf(L"  ItemCount : %d\n", itemCount);
    wprintf(L"----------------------------------------\n");

    if (g_logFile) {
        fwprintf(g_logFile, L"\n========================================\n");
        fwprintf(g_logFile, L"[Context Menu Detected]\n");
        fwprintf(g_logFile, L"  HWND      : 0x%p\n", static_cast<void*>(hwnd));
        fwprintf(g_logFile, L"  PID       : %lu\n", pid);
        fwprintf(g_logFile, L"  WinClass  : %ls\n", winClass);
        fwprintf(g_logFile, L"  WinTitle  : %ls\n", winTitle);
        fwprintf(g_logFile, L"  HMENU     : 0x%p\n", static_cast<void*>(hMenu));
        fwprintf(g_logFile, L"  ItemCount : %d\n", itemCount);
        fwprintf(g_logFile, L"----------------------------------------\n");
        fflush(g_logFile);
    }

    DumpMenu(hMenu);

    wprintf(L"========================================\n");
    if (g_logFile) {
        fwprintf(g_logFile, L"========================================\n");
        fflush(g_logFile);
    }
}

} // namespace

int wmain(int /*argc*/, wchar_t* /*argv*/[])
{
    _setmode(_fileno(stdout), _O_U16TEXT);

    wprintf(L"=== KeshiMenu10 Inspector ===\n");
    wprintf(L"Right-click anywhere to inspect the menu.\n");
    wprintf(L"Exit: Ctrl+C\n\n");

    _wfopen_s(&g_logFile, L"keshimenu10_inspector.log", L"w, ccs=UTF-16LE");
    if (g_logFile) {
        wprintf(L"Logging to: keshimenu10_inspector.log\n\n");
    }

    g_eventHook = SetWinEventHook(
        EVENT_SYSTEM_MENUPOPUPSTART,
        EVENT_SYSTEM_MENUPOPUPSTART,
        nullptr,
        WinEventProc,
        0,
        0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    if (!g_eventHook) {
        wprintf(L"ERROR: SetWinEventHook failed (%lu)\n", GetLastError());
        if (g_logFile) {
            std::fclose(g_logFile);
            g_logFile = nullptr;
        }
        return 1;
    }

    SetConsoleCtrlHandler(CtrlHandler, TRUE);

    MSG msg{};
    BOOL bRet = 0;
    while ((bRet = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (bRet == -1) {
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    UnhookWinEvent(g_eventHook);
    g_eventHook = nullptr;

    if (g_logFile) {
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }

    return 0;
}
