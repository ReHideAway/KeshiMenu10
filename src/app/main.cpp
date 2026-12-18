#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <cwchar>
#include <string>

#include "../hook/hook.h"

namespace {

constexpr UINT IDI_APP = 101;
constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT ID_RELOAD = 101;
constexpr UINT ID_OPEN_CONFIG_FOLDER = 102;
constexpr UINT ID_EXIT = 100;

NOTIFYICONDATAW g_nid{};
HWINEVENTHOOK g_winEventHook = nullptr;
UINT g_taskbarCreatedMsg = 0;
bool g_hookInstalled = false;

void CALLBACK OnWinEvent(
    HWINEVENTHOOK /*hWinEventHook*/,
    DWORD /*event*/,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD /*dwEventThread*/,
    DWORD /*dwmsEventTime*/)
{
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF) {
        return;
    }

    wchar_t cls[64] = {};
    if (!GetClassNameW(hwnd, cls, static_cast<int>(_countof(cls)))) {
        return;
    }

    if (_wcsicmp(cls, L"CabinetWClass") != 0 &&
        _wcsicmp(cls, L"ExploreWClass") != 0) {
        return;
    }

    ReInstallHook();
}

void AddTrayIcon(HWND hWnd, HICON hIcon)
{
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hWnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = hIcon;
    wcscpy_s(g_nid.szTip, L"KeshiMenu10");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

void OpenConfigFolder()
{
    wchar_t configPath[MAX_PATH] = {};
    if (!GetBlockListPath(configPath, static_cast<DWORD>(_countof(configPath)))) {
        return;
    }

    wchar_t fullPath[MAX_PATH] = {};
    DWORD fullLen = GetFullPathNameW(configPath, static_cast<DWORD>(_countof(fullPath)), fullPath, nullptr);
    const std::wstring resolvedPath =
        (fullLen > 0 && fullLen < _countof(fullPath)) ? fullPath : configPath;

    const size_t pos = resolvedPath.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return;
    }

    const std::wstring folder = resolvedPath.substr(0, pos + 1);
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (SUCCEEDED(hr)) {
        CoUninitialize();
    }
}

void Cleanup()
{
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    if (g_winEventHook) {
        UnhookWinEvent(g_winEventHook);
        g_winEventHook = nullptr;
    }
    if (g_hookInstalled) {
        UninstallHook();
        g_hookInstalled = false;
    }
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (g_taskbarCreatedMsg != 0 && msg == g_taskbarCreatedMsg) {
        Shell_NotifyIconW(NIM_ADD, &g_nid);
        ReInstallHook();
        return 0;
    }

    switch (msg) {
    case WM_TRAYICON:
        if (LOWORD(lParam) == WM_RBUTTONUP) {
            HMENU hMenu = CreatePopupMenu();
            if (!hMenu) {
                return 0;
            }
            AppendMenuW(hMenu, MF_STRING, ID_RELOAD, L"Reload");
            AppendMenuW(hMenu, MF_STRING, ID_OPEN_CONFIG_FOLDER, L"Open Config Folder");
            AppendMenuW(hMenu, MF_STRING, ID_EXIT, L"Exit");

            POINT pt{};
            GetCursorPos(&pt);
            SetForegroundWindow(hWnd);
            TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd, nullptr);
            PostMessageW(hWnd, WM_NULL, 0, 0);
            DestroyMenu(hMenu);
        }
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_RELOAD:
            ForceReload();
            break;
        case ID_OPEN_CONFIG_FOLDER:
            OpenConfigFolder();
            break;
        case ID_EXIT:
            PostQuitMessage(0);
            break;
        }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int)
{
    HANDLE hMutex = CreateMutexW(nullptr, FALSE, L"Local\\KeshiMenu10");
    if (!hMutex) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

    if (!InstallHook()) {
        CloseHandle(hMutex);
        return 1;
    }
    g_hookInstalled = true;

    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    HICON hAppIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP));
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = hAppIcon;
    wc.lpszClassName = L"KeshiMenu10Wnd";
    RegisterClassW(&wc);

    HWND hWnd = CreateWindowExW(
        0,
        L"KeshiMenu10Wnd",
        nullptr,
        0,
        0,
        0,
        0,
        0,
        HWND_MESSAGE,
        nullptr,
        hInstance,
        nullptr);
    if (!hWnd) {
        Cleanup();
        CloseHandle(hMutex);
        return 1;
    }

    AddTrayIcon(hWnd, hAppIcon);

    g_winEventHook = SetWinEventHook(
        EVENT_OBJECT_CREATE,
        EVENT_OBJECT_CREATE,
        nullptr,
        OnWinEvent,
        0,
        0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!g_winEventHook) {
        DestroyWindow(hWnd);
        Cleanup();
        CloseHandle(hMutex);
        return 1;
    }

    MSG msg{};
    BOOL bRet = 0;
    while ((bRet = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (bRet == -1) {
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    DestroyWindow(hWnd);
    Cleanup();
    CloseHandle(hMutex);
    return 0;
}
