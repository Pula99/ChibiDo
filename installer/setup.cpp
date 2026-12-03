#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <initializer_list>
#include <string>

#include "resource.h"

#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

constexpr wchar_t kAppName[] = L"ChibiDo";
constexpr wchar_t kVersion[] = L"1.0.6";
constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ChibiDo";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

constexpr int IDC_EDIT_PATH     = 100;
constexpr int IDC_BTN_BROWSE    = 101;
constexpr int IDC_CHK_STARTMENU = 102;
constexpr int IDC_CHK_DESKTOP   = 103;
constexpr int IDC_CHK_AUTOSTART = 104;
constexpr int IDC_CHK_LAUNCH    = 105;
constexpr int IDC_BTN_INSTALL   = 106;
constexpr int IDC_BTN_UNINSTALL = 107;
constexpr int IDC_BTN_CANCEL    = 108;

struct SetupContext {
    HINSTANCE hInst = nullptr;
    UINT dpi = 96;
    HFONT uiFont = nullptr;
    HFONT titleFont = nullptr;
    HICON appIcon = nullptr;
    HWND hwnd = nullptr;
    HWND editPath = nullptr;
    HWND btnBrowse = nullptr;
    HWND chkStartMenu = nullptr;
    HWND chkDesktop = nullptr;
    HWND chkAutoStart = nullptr;
    HWND chkLaunch = nullptr;
    HWND btnInstall = nullptr;
    HWND btnUninstall = nullptr;
    HWND btnCancel = nullptr;
    bool alreadyInstalled = false;
};

int ScaleDpi(int v, UINT dpi) {
    return MulDiv(v, static_cast<int>(dpi), 96);
}

std::wstring GetKnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        out = p;
        CoTaskMemFree(p);
    }
    return out;
}

std::wstring TrimTrailingSlashes(std::wstring s) {
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) {
        s.pop_back();
    }
    return s;
}

std::wstring GetDefaultInstallDir() {
    std::wstring localAppData = GetKnownFolder(FOLDERID_LocalAppData);
    return localAppData + L"\\Programs\\ChibiDo";
}

bool ReadInstalledLocation(std::wstring& outDir) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t buf[MAX_PATH]{};
    DWORD bytes = sizeof(buf);
    DWORD type = 0;
    LONG res = RegQueryValueExW(hKey, L"InstallLocation", nullptr, &type, reinterpret_cast<BYTE*>(buf), &bytes);
    RegCloseKey(hKey);
    if (res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != L'\0') {
        outDir = TrimTrailingSlashes(buf);
        return true;
    }
    return false;
}

std::wstring GetStartMenuFolder() {
    return GetKnownFolder(FOLDERID_Programs) + L"\\ChibiDo";
}

std::wstring GetDesktopShortcutPath() {
    return GetKnownFolder(FOLDERID_Desktop) + L"\\ChibiDo.lnk";
}

// Reject relative paths, drive roots, characters that cmd.exe would interpret,
// and Windows / Program Files system locations.
bool IsSafeInstallDir(const std::wstring& dir) {
    if (dir.size() < 4 || dir.size() >= MAX_PATH - 20) return false;
    bool driveAbs = std::iswalpha(dir[0]) && dir[1] == L':' && dir[2] == L'\\';
    bool unc = dir[0] == L'\\' && dir[1] == L'\\';
    if (!driveAbs && !unc) return false;
    if (dir.find_first_of(L"\"%^&|<>*?") != std::wstring::npos) return false;
    if (dir.find(L"\\..") != std::wstring::npos) return false;

    std::wstring lower = dir;
    for (auto& ch : lower) ch = static_cast<wchar_t>(std::towlower(ch));
    for (REFKNOWNFOLDERID id : { FOLDERID_Windows, FOLDERID_System }) {
        std::wstring sys = GetKnownFolder(id);
        for (auto& ch : sys) ch = static_cast<wchar_t>(std::towlower(ch));
        if (!sys.empty() && (lower == sys || lower.rfind(sys + L"\\", 0) == 0)) return false;
    }
    return true;
}

// Exact (case-insensitive) command-line switch matching instead of substring search
bool HasSwitch(int argc, wchar_t** argv, std::initializer_list<const wchar_t*> names) {
    for (int i = 1; i < argc; ++i) {
        for (const wchar_t* n : names) {
            if (_wcsicmp(argv[i], n) == 0) return true;
        }
    }
    return false;
}

bool EnsureDirectoryRecursive(const std::wstring& dir) {
    int res = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return res == ERROR_SUCCESS || res == ERROR_ALREADY_EXISTS || res == ERROR_FILE_EXISTS;
}

void StopRunningChibiDo() {
    HWND existing = FindWindowW(L"ChibiDoWidgetClass", L"ChibiDo");
    if (existing) {
        PostMessageW(existing, WM_CLOSE, 0, 0);
        Sleep(350);
    }

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    DWORD selfPid = GetCurrentProcessId();
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID != selfPid && _wcsicmp(pe.szExeFile, L"ChibiDo.exe") == 0) {
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                if (hProc) {
                    TerminateProcess(hProc, 0);
                    WaitForSingleObject(hProc, 2000);
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

bool ExtractResourceToFile(HINSTANCE hInst, UINT resId, const std::wstring& dstPath, DWORD* outErr = nullptr) {
    HRSRC res = FindResourceW(hInst, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!res) return false;
    DWORD size = SizeofResource(hInst, res);
    HGLOBAL loaded = LoadResource(hInst, res);
    if (!loaded || size == 0) return false;
    const void* data = LockResource(loaded);
    if (!data) return false;

    HANDLE hFile = CreateFileW(dstPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        if (outErr) *outErr = GetLastError();
        return false;
    }
    DWORD written = 0;
    BOOL ok = WriteFile(hFile, data, size, &written, nullptr);
    if (!ok && outErr) *outErr = GetLastError();
    CloseHandle(hFile);
    return ok && written == size;
}

bool CreateShortcut(
    const std::wstring& lnkPath,
    const std::wstring& targetExe,
    const std::wstring& args,
    const std::wstring& workDir,
    const std::wstring& desc,
    const std::wstring& iconPath) {
    IShellLinkW* psl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&psl)))) {
        return false;
    }

    psl->SetPath(targetExe.c_str());
    if (!args.empty()) psl->SetArguments(args.c_str());
    psl->SetWorkingDirectory(workDir.c_str());
    psl->SetDescription(desc.c_str());
    psl->SetIconLocation(iconPath.c_str(), 0);

    IPersistFile* ppf = nullptr;
    bool ok = false;
    if (SUCCEEDED(psl->QueryInterface(IID_PPV_ARGS(&ppf)))) {
        ok = SUCCEEDED(ppf->Save(lnkPath.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

void SetAutoStartRegistry(bool enable, const std::wstring& exePath) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return;
    }
    if (enable) {
        std::wstring cmd = L"\"" + exePath + L"\"";
        RegSetValueExW(hKey, kAppName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(hKey, kAppName);
    }
    RegCloseKey(hKey);

    // Remove any Task Manager "Startup: Disabled" flag so the choice made here takes effect
    // (and so uninstall leaves nothing behind).
    HKEY hApproved = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run",
            0, KEY_SET_VALUE, &hApproved) == ERROR_SUCCESS) {
        RegDeleteValueW(hApproved, kAppName);
        RegCloseKey(hApproved);
    }
}

void RegisterUninstallEntry(const std::wstring& installDir, const std::wstring& exePath, const std::wstring& uninstExe) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return;
    }

    auto setSz = [hKey](const wchar_t* name, const std::wstring& val) {
        RegSetValueExW(hKey, name, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(val.c_str()),
            static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
    };

    setSz(L"DisplayName", L"ChibiDo");
    setSz(L"DisplayVersion", kVersion);
    setSz(L"Publisher", L"ChibiDo Open Source");
    setSz(L"InstallLocation", installDir);
    setSz(L"DisplayIcon", exePath + L",0");
    setSz(L"UninstallString", L"\"" + uninstExe + L"\" /uninstall");
    setSz(L"QuietUninstallString", L"\"" + uninstExe + L"\" /S /uninstall");

    DWORD noModify = 1;
    DWORD estSizeKb = 2000;
    RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&noModify), sizeof(noModify));
    RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&noModify), sizeof(noModify));
    RegSetValueExW(hKey, L"EstimatedSize", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&estSizeKb), sizeof(estSizeKb));

    RegCloseKey(hKey);
}

bool BrowseForInstallFolder(HWND owner, std::wstring& inOutPath) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        return false;
    }

    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Choose ChibiDo Installation Folder");

    std::wstring seed = TrimTrailingSlashes(inOutPath);
    if (GetFileAttributesW(seed.c_str()) == INVALID_FILE_ATTRIBUTES) {
        size_t pos = seed.find_last_of(L"\\/");
        if (pos != std::wstring::npos) seed.resize(pos);
    }
    IShellItem* initItem = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(seed.c_str(), nullptr, IID_PPV_ARGS(&initItem)))) {
        dlg->SetFolder(initItem);
        initItem->Release();
    }

    bool picked = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* result = nullptr;
        if (SUCCEEDED(dlg->GetResult(&result))) {
            PWSTR raw = nullptr;
            if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &raw)) && raw) {
                std::wstring chosen = TrimTrailingSlashes(raw);
                CoTaskMemFree(raw);

                // Append \ChibiDo unless user picked a folder already named ChibiDo
                std::wstring lower = chosen;
                for (auto& ch : lower) ch = static_cast<wchar_t>(std::towlower(ch));
                if (lower.size() < 7 || lower.compare(lower.size() - 7, 7, L"chibido") != 0) {
                    chosen += L"\\ChibiDo";
                }
                inOutPath = std::move(chosen);
                picked = true;
            }
            result->Release();
        }
    }
    dlg->Release();
    return picked;
}

bool PerformInstall(
    HINSTANCE hInst,
    const std::wstring& chosenDir,
    bool mkStartMenu,
    bool mkDesktop,
    bool autoStart,
    bool launchAfter,
    std::wstring& outError) {
    std::wstring dir = TrimTrailingSlashes(chosenDir);
    if (!IsSafeInstallDir(dir)) {
        outError = L"Please specify a valid, absolute installation folder (not a drive root or system folder).";
        return false;
    }

    StopRunningChibiDo();

    if (!EnsureDirectoryRecursive(dir)) {
        outError = L"Could not create installation folder:\n" + dir + L"\n\nChoose a user-writable folder or run Setup as Administrator.";
        return false;
    }

    std::wstring exePath = dir + L"\\ChibiDo.exe";
    DWORD errCode = 0;
    if (!ExtractResourceToFile(hInst, IDR_PAYLOAD_EXE, exePath, &errCode)) {
        if (errCode == ERROR_ACCESS_DENIED) {
            outError = L"Access denied writing to:\n" + dir + L"\n\nPlease choose another folder or run Setup as Administrator.";
        } else {
            outError = L"Failed to extract ChibiDo.exe. Please close any running instance and retry.";
        }
        return false;
    }

    ExtractResourceToFile(hInst, IDR_PAYLOAD_README, dir + L"\\README.md");
    ExtractResourceToFile(hInst, IDR_PAYLOAD_LICENSE, dir + L"\\LICENSE");
    ExtractResourceToFile(hInst, IDR_PAYLOAD_FIREWALL, dir + L"\\block_network.ps1");
    ExtractResourceToFile(hInst, IDR_PAYLOAD_NOTES, dir + L"\\RELEASE_NOTES.md");

    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    std::wstring uninstExe = dir + L"\\Uninstall.exe";
    CopyFileW(selfPath, uninstExe.c_str(), FALSE);

    if (mkStartMenu) {
        std::wstring smDir = GetStartMenuFolder();
        EnsureDirectoryRecursive(smDir);
        CreateShortcut(smDir + L"\\ChibiDo.lnk", exePath, L"", dir, L"ChibiDo Offline Desktop Companion Widget", exePath);
        CreateShortcut(smDir + L"\\Uninstall ChibiDo.lnk", uninstExe, L"/uninstall", dir, L"Uninstall ChibiDo", exePath);
    }
    if (mkDesktop) {
        CreateShortcut(GetDesktopShortcutPath(), exePath, L"", dir, L"ChibiDo Offline Desktop Companion Widget", exePath);
    }
    SetAutoStartRegistry(autoStart, exePath);
    RegisterUninstallEntry(dir, exePath, uninstExe);

    if (launchAfter) {
        ShellExecuteW(nullptr, L"open", exePath.c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
    }
    return true;
}

void DeleteDirectoryAndSelfLater(const std::wstring& dir, const std::wstring& selfExe) {
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring cmdLine =
        L"cmd.exe /c ping 127.0.0.1 -n 2 >nul & del /f /q \"" + selfExe +
        L"\" & rmdir /q \"" + dir + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, tmpDir, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        MoveFileExW(selfExe.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        MoveFileExW(dir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
}

bool PerformUninstall(bool silent) {
    if (!silent) {
        int ans = MessageBoxW(
            nullptr,
            L"Uninstall ChibiDo from your computer?\n\nYour tasks are saved separately in %APPDATA%\\ChibiDo.",
            L"Uninstall ChibiDo",
            MB_YESNO | MB_ICONQUESTION);
        if (ans != IDYES) return false;
    }

    bool removeTasksData = false;
    if (!silent) {
        int dataAns = MessageBoxW(
            nullptr,
            L"Do you also want to delete your saved quests and preferences in %APPDATA%\\ChibiDo?",
            L"Remove Saved Data?",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        removeTasksData = (dataAns == IDYES);
    }

    std::wstring dir;
    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    std::wstring selfStr(selfPath);

    if (!ReadInstalledLocation(dir) || !IsSafeInstallDir(dir)) {
        size_t sl = selfStr.find_last_of(L"\\/");
        dir = (sl != std::wstring::npos) ? selfStr.substr(0, sl) : GetDefaultInstallDir();
    }

    StopRunningChibiDo();
    SetAutoStartRegistry(false, L"");
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);

    std::wstring smDir = GetStartMenuFolder();
    DeleteFileW((smDir + L"\\ChibiDo.lnk").c_str());
    DeleteFileW((smDir + L"\\Uninstall ChibiDo.lnk").c_str());
    RemoveDirectoryW(smDir.c_str());
    DeleteFileW((GetKnownFolder(FOLDERID_Programs) + L"\\ChibiDo.lnk").c_str());
    DeleteFileW(GetDesktopShortcutPath().c_str());

    DeleteFileW((dir + L"\\ChibiDo.exe").c_str());
    DeleteFileW((dir + L"\\README.md").c_str());
    DeleteFileW((dir + L"\\LICENSE").c_str());
    DeleteFileW((dir + L"\\block_network.ps1").c_str());
    DeleteFileW((dir + L"\\RELEASE_NOTES.md").c_str());

    if (removeTasksData) {
        std::wstring appDataDir = GetKnownFolder(FOLDERID_RoamingAppData) + L"\\ChibiDo";
        DeleteFileW((appDataDir + L"\\state.json").c_str());
        DeleteFileW((appDataDir + L"\\state.tmp").c_str());
        RemoveDirectoryW(appDataDir.c_str());
    }

    std::wstring uninstExe = dir + L"\\Uninstall.exe";
    if (_wcsicmp(selfStr.c_str(), uninstExe.c_str()) == 0) {
        DeleteDirectoryAndSelfLater(dir, uninstExe);
    } else {
        DeleteFileW(uninstExe.c_str());
        RemoveDirectoryW(dir.c_str());
    }

    if (!silent) {
        MessageBoxW(nullptr, L"ChibiDo has been uninstalled.", L"ChibiDo Setup", MB_OK | MB_ICONINFORMATION);
    }
    return true;
}

LRESULT CALLBACK SetupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<SetupContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            ctx = reinterpret_cast<SetupContext*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
            ctx->hwnd = hwnd;
            return TRUE;
        }
        case WM_CREATE: {
            UINT dpi = GetDpiForWindow(hwnd);
            if (dpi == 0) dpi = 96;
            ctx->dpi = dpi;
            auto S = [dpi](int v) { return ScaleDpi(v, dpi); };

            NONCLIENTMETRICSW ncm{ sizeof(ncm) };
            SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi);
            ctx->uiFont = CreateFontIndirectW(&ncm.lfMessageFont);
            LOGFONTW lfTitle = ncm.lfMessageFont;
            lfTitle.lfHeight = -S(19);
            lfTitle.lfWeight = FW_BOLD;
            ctx->titleFont = CreateFontIndirectW(&lfTitle);

            ctx->appIcon = static_cast<HICON>(LoadImageW(
                ctx->hInst, MAKEINTRESOURCEW(IDI_SETUP_ICON), IMAGE_ICON, S(48), S(48), LR_DEFAULTCOLOR));

            HWND hIcon = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE | SS_ICON,
                S(22), S(18), S(48), S(48), hwnd, nullptr, ctx->hInst, nullptr);
            SendMessageW(hIcon, STM_SETICON, reinterpret_cast<WPARAM>(ctx->appIcon), 0);

            HWND hTitle = CreateWindowExW(0, L"STATIC", L"ChibiDo Setup", WS_CHILD | WS_VISIBLE,
                S(84), S(18), S(410), S(26), hwnd, nullptr, ctx->hInst, nullptr);
            SendMessageW(hTitle, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->titleFont), TRUE);

            HWND hSub = CreateWindowExW(0, L"STATIC",
                L"Version 1.0.6  \x2022  Strictly Offline Desktop Companion Widget",
                WS_CHILD | WS_VISIBLE,
                S(84), S(46), S(410), S(20), hwnd, nullptr, ctx->hInst, nullptr);
            SendMessageW(hSub, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);

            HWND hPathLbl = CreateWindowExW(0, L"STATIC", L"Destination folder:",
                WS_CHILD | WS_VISIBLE,
                S(22), S(82), S(460), S(18), hwnd, nullptr, ctx->hInst, nullptr);
            SendMessageW(hPathLbl, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);

            std::wstring initialDir;
            ctx->alreadyInstalled = ReadInstalledLocation(initialDir);
            if (!ctx->alreadyInstalled) {
                initialDir = GetDefaultInstallDir();
            }

            ctx->editPath = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", initialDir.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                S(22), S(104), S(374), S(26), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_PATH)), ctx->hInst, nullptr);
            SendMessageW(ctx->editPath, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);
            SendMessageW(ctx->editPath, EM_SETLIMITTEXT, MAX_PATH - 20, 0);

            ctx->btnBrowse = CreateWindowExW(0, L"BUTTON", L"Browse...",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                S(404), S(104), S(90), S(26), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BROWSE)), ctx->hInst, nullptr);
            SendMessageW(ctx->btnBrowse, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);

            ctx->chkStartMenu = CreateWindowExW(0, L"BUTTON", L"Create Start Menu shortcuts (app & uninstaller)",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                S(24), S(144), S(470), S(22), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_STARTMENU)), ctx->hInst, nullptr);
            ctx->chkDesktop = CreateWindowExW(0, L"BUTTON", L"Create Desktop shortcut",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                S(24), S(170), S(470), S(22), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_DESKTOP)), ctx->hInst, nullptr);
            ctx->chkAutoStart = CreateWindowExW(0, L"BUTTON", L"Start ChibiDo automatically when Windows starts",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                S(24), S(196), S(470), S(22), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_AUTOSTART)), ctx->hInst, nullptr);
            ctx->chkLaunch = CreateWindowExW(0, L"BUTTON", L"Launch ChibiDo after installation",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                S(24), S(222), S(470), S(22), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_LAUNCH)), ctx->hInst, nullptr);

            for (HWND chk : { ctx->chkStartMenu, ctx->chkDesktop, ctx->chkAutoStart, ctx->chkLaunch }) {
                SendMessageW(chk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);
            }
            SendMessageW(ctx->chkStartMenu, BM_SETCHECK, BST_CHECKED, 0);
            SendMessageW(ctx->chkAutoStart, BM_SETCHECK, BST_CHECKED, 0);
            SendMessageW(ctx->chkLaunch, BM_SETCHECK, BST_CHECKED, 0);

            if (ctx->alreadyInstalled) {
                ctx->btnUninstall = CreateWindowExW(0, L"BUTTON", L"Uninstall",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                    S(22), S(264), S(96), S(30), hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_UNINSTALL)), ctx->hInst, nullptr);
                SendMessageW(ctx->btnUninstall, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);
            }

            ctx->btnInstall = CreateWindowExW(0, L"BUTTON", ctx->alreadyInstalled ? L"Update" : L"Install",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                S(294), S(264), S(96), S(30), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_INSTALL)), ctx->hInst, nullptr);
            ctx->btnCancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                S(398), S(264), S(96), S(30), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CANCEL)), ctx->hInst, nullptr);
            SendMessageW(ctx->btnInstall, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);
            SendMessageW(ctx->btnCancel, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->uiFont), TRUE);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDC_BTN_BROWSE) {
                wchar_t buf[MAX_PATH]{};
                GetWindowTextW(ctx->editPath, buf, MAX_PATH);
                std::wstring path(buf);
                if (BrowseForInstallFolder(hwnd, path)) {
                    SetWindowTextW(ctx->editPath, path.c_str());
                }
            } else if (id == IDC_BTN_INSTALL) {
                wchar_t buf[MAX_PATH]{};
                GetWindowTextW(ctx->editPath, buf, MAX_PATH);
                std::wstring chosenDir(buf);

                bool mkStart = SendMessageW(ctx->chkStartMenu, BM_GETCHECK, 0, 0) == BST_CHECKED;
                bool mkDesk = SendMessageW(ctx->chkDesktop, BM_GETCHECK, 0, 0) == BST_CHECKED;
                bool autoSt = SendMessageW(ctx->chkAutoStart, BM_GETCHECK, 0, 0) == BST_CHECKED;
                bool launch = SendMessageW(ctx->chkLaunch, BM_GETCHECK, 0, 0) == BST_CHECKED;

                std::wstring err;
                if (PerformInstall(ctx->hInst, chosenDir, mkStart, mkDesk, autoSt, launch, err)) {
                    if (!launch) {
                        MessageBoxW(hwnd, L"ChibiDo was installed successfully!", L"ChibiDo Setup", MB_OK | MB_ICONINFORMATION);
                    }
                    DestroyWindow(hwnd);
                } else {
                    MessageBoxW(hwnd, err.c_str(), L"ChibiDo Setup Error", MB_OK | MB_ICONERROR);
                }
            } else if (id == IDC_BTN_UNINSTALL) {
                if (PerformUninstall(false)) {
                    DestroyWindow(hwnd);
                }
            } else if (id == IDC_BTN_CANCEL) {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
        }
        case WM_DESTROY:
            if (ctx->uiFont) DeleteObject(ctx->uiFont);
            if (ctx->titleFont) DeleteObject(ctx->titleFont);
            if (ctx->appIcon) DestroyIcon(ctx->appIcon);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    // Mitigate DLL search-order hijacking (e.g. malicious DLLs planted in Downloads)
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetDllDirectoryW(L"");

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool silent = argv && HasSwitch(argc, argv, { L"/s", L"-s", L"/silent", L"-silent" });
    bool uninstall = argv && HasSwitch(argc, argv, { L"/uninstall", L"-uninstall", L"/u", L"-u" });
    if (argv) LocalFree(argv);

    int exitCode = 0;
    if (uninstall) {
        PerformUninstall(silent);
    } else if (silent) {
        std::wstring err;
        std::wstring targetDir;
        if (!ReadInstalledLocation(targetDir)) {
            targetDir = GetDefaultInstallDir();
        }
        if (!PerformInstall(hInstance, targetDir, true, false, true, false, err)) {
            exitCode = 1;
        }
    } else {
        SetupContext ctx{};
        ctx.hInst = hInstance;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = SetupWndProc;
        wc.hInstance = hInstance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.lpszClassName = L"ChibiDoSetupWnd";
        wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_SETUP_ICON));
        RegisterClassExW(&wc);

        UINT sysDpi = GetDpiForSystem();
        if (sysDpi == 0) sysDpi = 96;
        RECT rc{ 0, 0, ScaleDpi(516, sysDpi), ScaleDpi(312, sysDpi) };
        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        AdjustWindowRectExForDpi(&rc, style, FALSE, 0, sysDpi);
        int winW = rc.right - rc.left;
        int winH = rc.bottom - rc.top;

        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int x = (work.left + work.right - winW) / 2;
        int y = (work.top + work.bottom - winH) / 2;

        HWND hwnd = CreateWindowExW(
            0, L"ChibiDoSetupWnd", L"ChibiDo Setup",
            style,
            x, y, winW, winH,
            nullptr, nullptr, hInstance, &ctx);
        if (hwnd) {
            ShowWindow(hwnd, SW_SHOWNORMAL);
            UpdateWindow(hwnd);
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                if (!IsDialogMessageW(hwnd, &msg)) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
        }
    }

    if (SUCCEEDED(hrCom)) CoUninitialize();
    return exitCode;
}
