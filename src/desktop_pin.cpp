#include "desktop_pin.hpp"

#include <cstdarg>
#include <cwchar>
#include <string>

namespace chibido {

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"ChibiDo";

// Small diagnostic log: %APPDATA%\ChibiDo\pin.log (local only, capped at 64 KB)
void PinLog(const wchar_t* fmt, ...) {
    wchar_t appData[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH)) return;
    std::wstring path = std::wstring(appData) + L"\\ChibiDo\\pin.log";

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) && fad.nFileSizeLow > 64 * 1024) {
        DeleteFileW(path.c_str());
    }

    wchar_t msg[512]{};
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(msg, _countof(msg), _TRUNCATE, fmt, args);
    va_end(args);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t line[640]{};
    _snwprintf_s(line, _countof(line), _TRUNCATE, L"%04d-%02d-%02d %02d:%02d:%02d.%03d  %s\r\n",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);

    int n = WideCharToMultiByte(CP_UTF8, 0, line, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return;
    std::string utf8(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8.data(), n, nullptr, nullptr);

    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    CloseHandle(h);
}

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
    PinLog(L"=== Attach: mode=%s progman=%p tray=%p",
           mode == PinMode::WorkerW ? L"WorkerW" : L"SmartBottom",
           FindWindowW(L"Progman", nullptr), FindWindowW(L"Shell_TrayWnd", nullptr));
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
        // Ask Explorer to create the wallpaper WorkerW layer (no-op if it already exists)
        SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL | SMTO_ABORTIFHUNG, 1000, &result);
    }

    WorkerSearchState state{};
    EnumWindows(EnumWindowsForWorkerProc, reinterpret_cast<LPARAM>(&state));
    return state.workerW;
}

// Window just above Progman in the top-level z-order. Inserting "after" it places the
// widget directly above the desktop: behind all apps, but never behind the wallpaper.
// (HWND_BOTTOM would put it BELOW Progman, i.e. hidden behind the desktop on Win11.)
HWND DesktopPinManager::DesktopInsertAfter() const {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return HWND_BOTTOM;
    HWND above = GetWindow(progman, GW_HWNDPREV);
    while (above == hwnd_) above = GetWindow(above, GW_HWNDPREV);
    return above ? above : HWND_TOP;
}

// The window's real parent. GetParent() is wrong here: for a WS_POPUP window it returns the
// OWNER (null), even after SetParent() has placed it inside the desktop WorkerW.
HWND DesktopPinManager::RealParent() const {
    HWND p = GetAncestor(hwnd_, GA_PARENT);
    return (p == nullptr || p == GetDesktopWindow()) ? nullptr : p;
}

bool DesktopPinManager::IsWorkerWSupported() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return false;
    DWORD_PTR result = 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL | SMTO_ABORTIFHUNG, 1000, &result);

    WorkerSearchState state{};
    EnumWindows(EnumWindowsForWorkerProc, reinterpret_cast<LPARAM>(&state));
    if (!state.workerW) return false;

    // Classic layout: WorkerW is a top-level sibling of Progman -> supported.
    // 24H2+ layout: WorkerW is a child of Progman -> our widget would be hidden.
    bool nested = GetAncestor(state.workerW, GA_PARENT) == progman;
    PinLog(L"WorkerW layout check: worker=%p nestedInProgman=%d -> %s",
           state.workerW, nested ? 1 : 0, nested ? L"NOT supported" : L"supported");
    return !nested;
}

void DesktopPinManager::FocusWidget() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (RealParent() != nullptr) {
        // Child of Explorer's desktop: activate the desktop's top-level window, then focus
        // our child (parent/child windows share an input queue, so SetFocus is allowed).
        SetForegroundWindow(GetAncestor(hwnd_, GA_ROOT));
        SetFocus(hwnd_);
    } else {
        SetForegroundWindow(hwnd_);
    }
}

void DesktopPinManager::EnsurePinned() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;

    static bool loggedOnce = false;
    if (!loggedOnce) {
        loggedOnce = true;
        RECT rc{};
        GetWindowRect(hwnd_, &rc);
        HWND below = GetWindow(hwnd_, GW_HWNDNEXT);
        wchar_t belowCls[64]{};
        if (below) GetClassNameW(below, belowCls, 64);
        PinLog(L"State: mode=%s parent=%p visible=%d rect=%d,%d,%d,%d windowBelow=%s",
               mode_ == PinMode::WorkerW ? L"WorkerW" : L"SmartBottom", RealParent(),
               IsWindowVisible(hwnd_), rc.left, rc.top, rc.right, rc.bottom, belowCls);
    }

    if (mode_ == PinMode::WorkerW) {
        HWND parent = RealParent();
        // NOTE: do not test IsWindowVisible(parent): on Windows 11 the wallpaper WorkerW
        // is often not flagged visible even though it is drawn. Healthy = attached to the
        // CURRENT desktop layer that Explorer is using.
        HWND current = FindWorkerW();
        bool healthy = parent && IsWindow(parent) && current && parent == current;
        if (healthy) {
            if (workerWFailures_ != 0) PinLog(L"WorkerW healthy again");
            workerWFailures_ = 0;
            return;
        }
        PinLog(L"WorkerW unhealthy: parent=%p current=%p failures=%d",
               parent, current, workerWFailures_ + 1);
        if (++workerWFailures_ <= 3) {
            ApplyWorkerWParent();
        } else if (parent != nullptr) {
            PinLog(L"WorkerW failing repeatedly -> falling back to SmartBottom placement");
            ApplySmartBottom();
        } else {
            SyncZOrder(false); // already detached: just keep it above the desktop
        }
        return;
    }

    // SmartBottom: make sure we are a top-level, visible window above the desktop.
    if (RealParent() != nullptr || !IsWindowVisible(hwnd_)) {
        PinLog(L"SmartBottom repair: parent=%p visible=%d", RealParent(), IsWindowVisible(hwnd_));
        ApplySmartBottom();
    }
}

void DesktopPinManager::ApplyWorkerWParent() {
    HWND worker = FindWorkerW();
    if (!worker) {
        PinLog(L"ApplyWorkerW: no WorkerW found -> SmartBottom placement");
        ApplySmartBottom();
        return;
    }
    if (RealParent() == worker) return;

    RECT rc{};
    GetWindowRect(hwnd_, &rc);

    // A window placed inside another must be WS_CHILD (not WS_POPUP), otherwise Windows
    // treats it inconsistently (GetParent() = null, z-order/position/drawing misbehave).
    LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
    SetWindowLongPtrW(hwnd_, GWL_STYLE, (style & ~static_cast<LONG_PTR>(WS_POPUP)) | WS_CHILD);
    SetParent(hwnd_, worker);
    POINT pt{ rc.left, rc.top };
    ScreenToClient(worker, &pt);
    SetWindowPos(hwnd_, HWND_TOP, pt.x, pt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    PinLog(L"ApplyWorkerW: attached to %p (visibleFlag=%d) at %d,%d",
           worker, IsWindowVisible(worker), rc.left, rc.top);
}

void DesktopPinManager::ApplySmartBottom() {
    if (RealParent() != nullptr) {
        RECT rc{};
        GetWindowRect(hwnd_, &rc);
        SetParent(hwnd_, nullptr);
        LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        SetWindowLongPtrW(hwnd_, GWL_STYLE, (style & ~static_cast<LONG_PTR>(WS_CHILD)) | WS_POPUP);
        SetWindowPos(hwnd_, nullptr, rc.left, rc.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        PinLog(L"Detached to top-level at %d,%d", rc.left, rc.top);
    }
    SyncZOrder(false);
}

bool DesktopPinManager::IsDesktopForeground() const {
    HWND fg = GetForegroundWindow();
    return IsDesktopClass(fg);
}

void DesktopPinManager::SyncZOrder(bool allowFrontWhileFocused) {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (RealParent() != nullptr) {
        return; // inside the desktop layer: z-order is handled by Explorer
    }

    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    }

    HWND fg = GetForegroundWindow();
    if (IsDesktopClass(fg) || (allowFrontWhileFocused && fg == hwnd_)) {
        SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        SetWindowPos(hwnd_, DesktopInsertAfter(), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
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

namespace {

constexpr wchar_t kStartupApprovedPath[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

std::wstring GetRunCommandForThisExe() {
    wchar_t exePath[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return {};
    return L"\"" + std::wstring(exePath) + L"\"";
}

bool ReadRunValue(std::wstring& out) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t buf[MAX_PATH + 16]{};
    DWORD size = sizeof(buf) - sizeof(wchar_t);
    DWORD type = 0;
    LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
    RegCloseKey(hKey);
    if (res != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || buf[0] == L'\0') return false;
    out = buf;
    return true;
}

// Task Manager's Startup tab "Disabled" state: first byte is odd (e.g. 0x03) when disabled.
bool IsBlockedInTaskManager() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupApprovedPath, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    BYTE data[12]{};
    DWORD size = sizeof(data);
    DWORD type = 0;
    LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, data, &size);
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS && type == REG_BINARY && size >= 1 && (data[0] & 0x01) != 0;
}

void ClearTaskManagerBlock() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupApprovedPath, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueW(hKey, kRunValueName); // no entry = enabled
        RegCloseKey(hKey);
    }
}

} // namespace

bool IsStartWithWindowsEnabled() {
    std::wstring cmd;
    return ReadRunValue(cmd) && !IsBlockedInTaskManager();
}

void RepairStartWithWindowsPath() {
    // If start-up is on but points to another (moved / deleted / older) ChibiDo.exe,
    // point it at this executable so it actually launches at logon.
    std::wstring current;
    if (!ReadRunValue(current)) return;
    std::wstring expected = GetRunCommandForThisExe();
    if (!expected.empty() && _wcsicmp(current.c_str(), expected.c_str()) != 0) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            RegSetValueExW(hKey, kRunValueName, 0, REG_SZ,
                reinterpret_cast<const BYTE*>(expected.c_str()),
                static_cast<DWORD>((expected.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(hKey);
        }
    }
}

bool SetStartWithWindows(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    LONG res = ERROR_SUCCESS;
    if (enable) {
        std::wstring cmd = GetRunCommandForThisExe();
        if (cmd.empty()) {
            RegCloseKey(hKey);
            return false;
        }
        ClearTaskManagerBlock(); // user explicitly turned it on: undo a Task Manager "Disabled"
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
