#include "desktop_pin.hpp"

#include <cwchar>
#include <string>

namespace chibido {

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"ChibiDo";

bool IsDesktopClass(HWND hwnd) {
    if (!hwnd) return false;
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, 64) == 0) return false;
    return std::wcscmp(cls, L"Progman") == 0 || std::wcscmp(cls, L"WorkerW") == 0;
}

struct WorkerSearchState {
    HWND workerW = nullptr;
};

BOOL CALLBACK EnumWindowsForWorkerProc(HWND topHandle, LPARAM lParam) {
    HWND shellView = FindWindowExW(topHandle, nullptr, L"SHELLDLL_DefView", nullptr);
    if (shellView != nullptr) {
        auto* state = reinterpret_cast<WorkerSearchState*>(lParam);
        // Classic Win10/11: sibling WorkerW behind the SHELLDLL_DefView owner
        state->workerW = FindWindowExW(nullptr, topHandle, L"WorkerW", nullptr);
        if (state->workerW == nullptr) {
            // Win11 24H2+: WorkerW may be a child inside Progman
            state->workerW = FindWindowExW(topHandle, nullptr, L"WorkerW", nullptr);
        }
        return FALSE;
    }
    return TRUE;
}

} // namespace

DesktopPinManager::~DesktopPinManager() {
    Detach();
}

void DesktopPinManager::Attach(HWND hwnd, PinMode mode) {
    hwnd_ = hwnd;
    mode_ = mode;
    s_instance = this;

    if (!fgHook_) {
        fgHook_ = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, WinEventProc, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    if (!minHook_) {
        minHook_ = SetWinEventHook(
            EVENT_SYSTEM_MINIMIZEEND, EVENT_SYSTEM_MINIMIZEEND,
            nullptr, WinEventProc, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }

    SetMode(mode_);
}

void DesktopPinManager::Detach() {
    if (fgHook_) {
        UnhookWinEvent(fgHook_);
        fgHook_ = nullptr;
    }
    if (minHook_) {
        UnhookWinEvent(minHook_);
        minHook_ = nullptr;
    }
    if (s_instance == this) {
        s_instance = nullptr;
    }
    hwnd_ = nullptr;
}

void DesktopPinManager::SetMode(PinMode mode) {
    mode_ = mode;
    if (!hwnd_ || !IsWindow(hwnd_)) return;

    if (mode_ == PinMode::WorkerW) {
        ApplyWorkerWParent();
    } else {
        ApplySmartBottom();
    }
}

HWND DesktopPinManager::FindWorkerW() const {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman) {
        DWORD_PTR result = 0;
        SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &result);
    }

    WorkerSearchState state{};
    EnumWindows(EnumWindowsForWorkerProc, reinterpret_cast<LPARAM>(&state));
    return state.workerW;
}

void DesktopPinManager::ApplyWorkerWParent() {
    HWND worker = FindWorkerW();
    if (!worker) {
        ApplySmartBottom();
        return;
    }

    RECT rc{};
    GetWindowRect(hwnd_, &rc);

    SetParent(hwnd_, worker);
    POINT pt{ rc.left, rc.top };
    ScreenToClient(worker, &pt);
    SetWindowPos(hwnd_, HWND_TOP, pt.x, pt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void DesktopPinManager::ApplySmartBottom() {
    if (GetParent(hwnd_) != nullptr) {
        RECT rc{};
        GetWindowRect(hwnd_, &rc);
        SetParent(hwnd_, nullptr);
        SetWindowPos(hwnd_, nullptr, rc.left, rc.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    SyncZOrder(false);
}

bool DesktopPinManager::IsDesktopForeground() const {
    HWND fg = GetForegroundWindow();
    return IsDesktopClass(fg);
}

void DesktopPinManager::SyncZOrder(bool allowFrontWhileFocused) {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (mode_ == PinMode::WorkerW && GetParent(hwnd_) != nullptr) {
        return;
    }

    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    }

    HWND fg = GetForegroundWindow();
    if (IsDesktopClass(fg) || (allowFrontWhileFocused && fg == hwnd_)) {
        SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        SetWindowPos(hwnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

void CALLBACK DesktopPinManager::WinEventProc(
    HWINEVENTHOOK,
    DWORD,
    HWND hwnd,
    LONG idObject,
    LONG,
    DWORD,
    DWORD) {
    if (idObject != OBJID_WINDOW || !s_instance || !s_instance->hwnd_) return;
    if (hwnd == s_instance->hwnd_) return;

    // Post back to widget thread via lightweight custom check or direct safe SetWindowPos
    PostMessageW(s_instance->hwnd_, WM_APP + 10, 0, 0);
}

POINT DesktopPinManager::GetDefaultBottomRightPosition(int widthPx, int heightPx) {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int rightMargin = 8;
    int x = work.right - widthPx - rightMargin;
    int y = work.bottom - heightPx;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;
    return { x, y };
}

bool IsStartWithWindowsEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > sizeof(wchar_t);
}

bool SetStartWithWindows(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    LONG res = ERROR_SUCCESS;
    if (enable) {
        wchar_t exePath[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) {
            RegCloseKey(hKey);
            return false;
        }
        std::wstring cmd = L"\"" + std::wstring(exePath) + L"\"";
        res = RegSetValueExW(
            hKey,
            kRunValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        res = RegDeleteValueW(hKey, kRunValueName);
        if (res == ERROR_FILE_NOT_FOUND) res = ERROR_SUCCESS;
    }

    RegCloseKey(hKey);
    return res == ERROR_SUCCESS;
}

void TrimProcessMemory() {
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

} // namespace chibido
