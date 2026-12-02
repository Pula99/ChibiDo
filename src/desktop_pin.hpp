#pragma once

#include "types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace chibido {

class DesktopPinManager {
public:
    DesktopPinManager() = default;
    ~DesktopPinManager();

    DesktopPinManager(const DesktopPinManager&) = delete;
    DesktopPinManager& operator=(const DesktopPinManager&) = delete;

    void Attach(HWND hwnd, PinMode mode);
    void Detach();
    void SetMode(PinMode mode);
    PinMode GetMode() const { return mode_; }

    // Checks current foreground window and updates Z-order for SmartBottom mode.
    void SyncZOrder(bool allowFrontWhileFocused = false);

    // Returns true if the desktop (Progman / WorkerW) is currently foreground.
    bool IsDesktopForeground() const;

    // Returns bottom-right position docked flush on top of the taskbar work area.
    static POINT GetDefaultBottomRightPosition(int widthPx, int heightPx);

private:
    static void CALLBACK WinEventProc(
        HWINEVENTHOOK hook,
        DWORD event,
        HWND hwnd,
        LONG idObject,
        LONG idChild,
        DWORD eventThread,
        DWORD eventTime);

    HWND FindWorkerW() const;
    void ApplyWorkerWParent();
    void ApplySmartBottom();

    HWND hwnd_ = nullptr;
    PinMode mode_ = PinMode::SmartBottom;
    HWINEVENTHOOK fgHook_ = nullptr;
    HWINEVENTHOOK minHook_ = nullptr;
    static inline DesktopPinManager* s_instance = nullptr;
};

// Startup registry helpers (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)
bool IsStartWithWindowsEnabled();
bool SetStartWithWindows(bool enable);

// Trims unused physical RAM pages from the working set.
void TrimProcessMemory();

} // namespace chibido
