#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>

#include "widget_window.hpp"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    // Enable Per-Monitor V2 DPI awareness for crisp text & sprites on any display scale
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Ensure single running instance
    HANDLE singleInstanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\ChibiDo_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"ChibiDoWidgetClass", L"ChibiDo");
        if (existing) {
            SetForegroundWindow(existing);
            PostMessageW(existing, WM_APP + 10, 0, 0);
        }
        if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
        return 0;
    }

    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    // When launched at Windows logon, Explorer (taskbar + desktop) may not be ready yet.
    // Wait up to 60 s for the shell, then give it a moment to finish building the desktop.
    if (!FindWindowW(L"Shell_TrayWnd", nullptr) || !FindWindowW(L"Progman", nullptr)) {
        for (int i = 0; i < 120 && (!FindWindowW(L"Shell_TrayWnd", nullptr) || !FindWindowW(L"Progman", nullptr)); ++i) {
            Sleep(500);
        }
        Sleep(3000);
    }

    int exitCode = 0;
    // If Explorer destroys our window (it was parented to the desktop WorkerW, which Explorer
    // recreates during logon or after a restart), rebuild the widget instead of silently quitting.
    constexpr int kMaxRecreates = 10;
    for (int attempt = 0; attempt <= kMaxRecreates; ++attempt) {
        chibido::WidgetWindow app;
        if (!app.Create(hInstance)) {
            if (attempt == 0) {
                MessageBoxW(nullptr, L"Failed to initialize ChibiDo window.", L"ChibiDo", MB_ICONERROR | MB_OK);
            }
            exitCode = 1;
            break;
        }
        exitCode = app.RunMessageLoop();
        if (!app.WasDestroyedUnexpectedly()) break;
        Sleep(2000); // let Explorer finish rebuilding the desktop before re-attaching
    }

    if (SUCCEEDED(hrCom)) {
        CoUninitialize();
    }
    if (singleInstanceMutex) {
        ReleaseMutex(singleInstanceMutex);
        CloseHandle(singleInstanceMutex);
    }
    return exitCode;
}
