#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>

#ifdef KESHIMENU10_HOOK_EXPORTS
#define KESHIMENU10_HOOK_API __declspec(dllexport)
#else
#define KESHIMENU10_HOOK_API __declspec(dllimport)
#endif

extern "C" {
KESHIMENU10_HOOK_API BOOL InstallHook();
KESHIMENU10_HOOK_API void UninstallHook();
KESHIMENU10_HOOK_API void ReInstallHook();
KESHIMENU10_HOOK_API void ForceReload();
KESHIMENU10_HOOK_API BOOL GetBlockListPath(wchar_t* outPath, DWORD outCch);
}
