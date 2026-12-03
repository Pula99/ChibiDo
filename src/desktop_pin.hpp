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

    // Periodic self-check: makes sure the widget is still attached to a live, visible
    // desktop layer (Explorer can hide/replace WorkerW at logon). Re-attaches or falls
    // back to SmartBottom so the widget never ends up running but invisible.
    void EnsurePinned();

    // Z-order slot directly above the desktop (Progman): behind apps, never behind wallpaper.
    HWND DesktopInsertAfter() const;

    // Real containing window (WorkerW) or nullptr when top-level.
    HWND RealParent() const;

    // Give the widget keyboard focus (works both top-level and inside the desktop layer,
    // where SetForegroundWindow on the widget itself is ignored by Windows).
    void FocusWidget();

    // Returns true if the desktop (Progman / WorkerW) is currently foreground.
    bool IsDesktopForeground() const;

    // False on the Windows 11 24H2+ desktop layout (WorkerW nested inside Progman), where a
    // window placed in the wallpaper layer is covered by the desktop and never visible.
    static bool IsWorkerWSupported();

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
    int workerWFailures_ = 0; // consecutive times the WorkerW layer was lost
    static inline DesktopPinManager* s_instance = nullptr;
};

// Startup registry helpers (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)
bool IsStartWithWindowsEnabled();
bool SetStartWithWindows(bool enable);
void RepairStartWithWindowsPath();

// Trims unused physical RAM pages from the working set.
void TrimProcessMemory();

} // namespace chibido
