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

    int exitCode = 0;
    {
        chibido::WidgetWindow app;
        if (app.Create(hInstance)) {
            exitCode = app.RunMessageLoop();
        } else {
            MessageBoxW(nullptr, L"Failed to initialize ChibiDo window.", L"ChibiDo", MB_ICONERROR | MB_OK);
            exitCode = 1;
        }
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
