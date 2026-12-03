#include "widget_window.hpp"
#include "resource.h"
#include "storage.hpp"

#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace chibido {

namespace {

constexpr wchar_t kWndClassName[] = L"ChibiDoWidgetClass";
constexpr UINT kTrayIconId = 1;
constexpr UINT WM_TRAY_CALLBACK = WM_APP + 1;
constexpr UINT WM_SYNC_ZORDER = WM_APP + 10;

constexpr UINT_PTR TIMER_ANIM = 1;
constexpr UINT_PTR TIMER_CARET = 2;
constexpr UINT_PTR TIMER_IDLE_BLINK = 3;
constexpr UINT_PTR TIMER_PIN_CHECK = 4;

constexpr UINT CMD_ADD_TASK = 1001;
constexpr UINT CMD_CLEAR_DEFEATED = 1002;
constexpr UINT CMD_PIN_SMART = 1003;
constexpr UINT CMD_PIN_WORKERW = 1004;
constexpr UINT CMD_RESET_POS = 1005;
constexpr UINT CMD_START_WIN = 1006;
constexpr UINT CMD_EXIT = 1007;
constexpr UINT CMD_OPEN_AVATAR_PICKER = 1008;
constexpr UINT CMD_AVATAR_BASE = 1020; // 1020..1024 for Samurai, Cat, Dog, Rabbit, Dragon

// Transparent floating canvas geometry in DIPs
constexpr float kSurfW = 376.0f;
constexpr float kSurfH = 492.0f;
constexpr float kLeftPad = 14.0f;
constexpr float kCardW = 304.0f;      // cards occupy x = 14..318
constexpr float kRightColX = 346.0f;  // vertical bamboo bar & '+' center x

// Companion patrol bounds along the bottom taskbar edge
constexpr float kSamuraiSize = 96.0f;
constexpr float kSamuraiMinX = 12.0f;
constexpr float kSamuraiMaxX = 268.0f;
constexpr float kPi = 3.14159265f;

struct AvatarBehavior {
    float baseSpeed;
    float specialSpeed;
    float walkPhaseRate;
    DWORD pauseMs;
    DWORD blinkMs;
    int idleQuirkFrame;
    DWORD focusMs;
    DWORD actionMs;
    DWORD clickActionMs;
    DWORD victoryMs;
};

const AvatarBehavior& GetAvatarBehavior(AvatarKind kind) {
    static constexpr AvatarBehavior kTable[kAvatarCount] = {
        // Samurai: disciplined march, crisp stops, sword guard & multi-slash
        { 40.0f, 40.0f,  7.5f, 1800, 240, 2, 2400, 1650,  620, 3200 },
        // Ginger Cat: cozy prowl + periodic sprints, long catnap loaf & yawns, affectionate paw-pat
        { 32.0f, 74.0f,  6.8f, 3000, 520, 3, 1850, 1300,  900, 2700 },
        // Dog: fast bouncy golden puppy trot, happy look-up & sleep/yawn pauses, joyful leaps
        { 58.0f, 74.0f,  9.8f,  950, 240, 3, 1900, 1450,  950, 3000 },
        // Rabbit: discrete springy bunny hop-and-pause, cozy sleep/yawn, binky jumps
        { 44.0f, 44.0f,  5.0f, 1550, 300, 3, 1750, 1400,  950, 2850 },
        // Black Cat: nimble stealthy tuxedo kitty prowl + curious perks, starry-tail leaps
        { 38.0f, 80.0f,  7.6f, 2400, 440, 1, 1700, 1250,  880, 2700 },
    };
    size_t idx = static_cast<size_t>(kind);
    return kTable[idx < kAvatarCount ? idx : 0];
}

struct AvatarTheme {
    UINT32 activeBg;
    UINT32 activeHover;
    UINT32 activePill;
    UINT32 doneBg;
    UINT32 doneHover;
    UINT32 donePill;
    UINT32 gaugeTrack;
    UINT32 gaugeJoint;
    UINT32 gaugeFill;
    UINT32 gaugeHighlight;
    UINT32 plusTint;
    const wchar_t* activeHeader;
    const wchar_t* doneHeader;
    const wchar_t* emptyActiveText;
    const wchar_t* placeholderText;
};

const AvatarTheme& GetAvatarTheme(AvatarKind kind) {
    static constexpr AvatarTheme kThemes[kAvatarCount] = {
        // Samurai: classic dojo sage & parchment + bamboo gauge
        { 0xC5D0BD, 0xB4C2AB, 0xB3C1AA, 0xECE7D7, 0xDFD9C7, 0xDFD9C7,
          0xC9D0BC, 0xB4BBA5, 0x6D9C48, 0x98C66D, 0xE6E0CA,
          L"ACTIVE QUESTS", L"DEFEATED TASKS", L"All quests defeated! Tap + to add", L"Type quest & press Enter..." },
        // Ginger Cat: warm apricot-cream & milk parchment + ginger gauge
        { 0xF3D7B6, 0xE7C59E, 0xE5C198, 0xF7ECE0, 0xEADBC9, 0xEADBC9,
          0xEFE0CC, 0xDEC9AF, 0xE2883F, 0xF5B678, 0xF4DFC6,
          L"KITTY TASKS", L"PURR-FECTLY DONE", L"Nap time! Tap + to add a task", L"Type kitty task & press Enter..." },
        // Dog: warm golden-honey & ivory + sunny amber gauge
        { 0xF2DFB8, 0xE6CF9F, 0xE4CC9A, 0xF8F2E5, 0xEDE3CE, 0xEDE3CE,
          0xEFE4CE, 0xDCCBAD, 0xD68F38, 0xEDB568, 0xF5E9D3,
          L"PUPPY TASKS", L"GOOD PUPPY DONE", L"All caught up! Tap + to add", L"Type puppy task & press Enter..." },
        // Rabbit: soft blossom-rose & warm cream + blush gauge
        { 0xF0D7D5, 0xE3C4C2, 0xE1C1BF, 0xF8EFEA, 0xEBDDD6, 0xEBDDD6,
          0xF0E1DF, 0xDEC9C7, 0xD57781, 0xEEA6AE, 0xF4E2E0,
          L"BUNNY TASKS", L"HOPPED & DONE", L"All hopped through! Tap + to add", L"Type bunny task & press Enter..." },
        // Black Cat: misty lavender-slate & soft pearl + indigo-gold gauge
        { 0xD4D6E4, 0xC2C5D8, 0xC0C3D6, 0xEEEDF4, 0xDFDEE9, 0xDFDEE9,
          0xDCDEEA, 0xC6C9DA, 0x555B82, 0xEBC65E, 0xE4E5F0,
          L"NIGHT TASKS", L"COZY & DONE", L"All clear! Tap + to add a task", L"Type night task & press Enter..." },
    };
    size_t idx = static_cast<size_t>(kind);
    return kThemes[idx < kAvatarCount ? idx : 0];
}

template <typename T>
void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

bool PointInRect(float x, float y, const D2D1_RECT_F& r) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

float EaseOutCubic(float t) {
    float inv = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - inv * inv * inv;
}

} // namespace

WidgetWindow::~WidgetWindow() {
    RemoveTrayIcon();
    pinMgr_.Detach();
    ReleaseDeviceResources();
    if (trayIcon_) {
        DestroyIcon(trayIcon_);
        trayIcon_ = nullptr;
    }
    SafeRelease(wicFactory_);
    SafeRelease(dwriteFactory_);
    SafeRelease(d2dFactory_);
}

bool WidgetWindow::InitFactories() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory_))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(&dwriteFactory_)))) {
        return false;
    }
    if (FAILED(CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&wicFactory_)))) {
        return false;
    }

    dwriteFactory_->CreateTextFormat(
        L"Trebuchet MS", nullptr,
        DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        14.0f, L"en-us", &fmtSection_);
    if (fmtSection_) {
        fmtSection_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    dwriteFactory_->CreateTextFormat(
        L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.5f, L"en-us", &fmtBody_);
    if (fmtBody_) {
        fmtBody_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        fmtBody_->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    }

    dwriteFactory_->CreateTextFormat(
        L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        10.5f, L"en-us", &fmtSmall_);
    if (fmtSmall_) {
        fmtSmall_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmtSmall_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    dwriteFactory_->CreateTextFormat(
        L"Trebuchet MS", nullptr,
        DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.0f, L"en-us", &fmtPercent_);
    if (fmtPercent_) {
        fmtPercent_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmtPercent_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    dwriteFactory_->CreateTextFormat(
        L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.0f, L"en-us", &fmtInput_);
    if (fmtInput_) {
        fmtInput_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmtInput_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    samurai_.Initialize(wicFactory_);
    return true;
}

bool WidgetWindow::RecreateSurface(UINT dpi) {
    dpi_ = dpi ? dpi : 96;
    ReleaseDeviceResources();

    int pxW = PxFromDip(kSurfW);
    int pxH = PxFromDip(kSurfH);
    surfPxW_ = pxW;
    surfPxH_ = pxH;

    HDC screenDC = GetDC(nullptr);
    memDC_ = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!memDC_) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = pxW;
    bmi.bmiHeader.biHeight = -pxH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    dibBmp_ = CreateDIBSection(memDC_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dibBmp_) return false;
    oldBmp_ = SelectObject(memDC_, dibBmp_);

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi_),
        static_cast<float>(dpi_));

    if (FAILED(d2dFactory_->CreateDCRenderTarget(&props, &dcTarget_))) {
        return false;
    }

    RECT bindRc{ 0, 0, pxW, pxH };
    if (FAILED(dcTarget_->BindDC(memDC_, &bindRc))) {
        return false;
    }

    if (FAILED(dcTarget_->CreateSolidColorBrush(D2D1::ColorF(0x000000), &brush_))) {
        return false;
    }

    samurai_.EnsureBitmap(dcTarget_);
    return true;
}

void WidgetWindow::ReleaseDeviceResources() {
    samurai_.ReleaseDeviceResources();
    SafeRelease(brush_);
    SafeRelease(dcTarget_);
    if (memDC_) {
        if (oldBmp_) {
            SelectObject(memDC_, oldBmp_);
            oldBmp_ = nullptr;
        }
        if (dibBmp_) {
            DeleteObject(dibBmp_);
            dibBmp_ = nullptr;
        }
        DeleteDC(memDC_);
        memDC_ = nullptr;
    }
}

bool WidgetWindow::Create(HINSTANCE hInstance) {
    hInstance_ = hInstance;
    if (!InitFactories()) return false;

    state_ = LoadAppState();
    samurai_.SetAvatar(state_.avatar);
    // On the Windows 11 24H2+ desktop layout the WorkerW mode leaves the widget invisible:
    // switch such users to Smart Bottom automatically.
    if (state_.pinMode == PinMode::WorkerW && !DesktopPinManager::IsWorkerWSupported()) {
        state_.pinMode = PinMode::SmartBottom;
        SaveAppStateAtomic(state_);
    }

    RepairStartWithWindowsPath();
    state_.startWithWindows = IsStartWithWindowsEnabled(); // registry is the source of truth

    displayedProgress_ = targetProgress_ = startProgress_ = ComputeTargetProgress();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWndClassName;
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(IDI_CHIBIDO));
    // The class may already exist when the widget is rebuilt after Explorer destroyed it
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");

    UINT sysDpi = GetDpiForSystem();
    dpi_ = sysDpi ? sysDpi : 96;

    int initW = PxFromDip(kSurfW);
    int initH = PxFromDip(kSurfH);

    POINT pos{ state_.windowX, state_.windowY };
    if (pos.x < 0 || pos.y < 0) {
        pos = DesktopPinManager::GetDefaultBottomRightPosition(initW, initH);
    } else {
        RECT testRc{ pos.x, pos.y, pos.x + initW, pos.y + initH };
        if (MonitorFromRect(&testRc, MONITOR_DEFAULTTONULL) == nullptr) {
            pos = DesktopPinManager::GetDefaultBottomRightPosition(initW, initH);
        }
    }

    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW,
        kWndClassName,
        L"ChibiDo",
        WS_POPUP | WS_VISIBLE,
        pos.x, pos.y, initW, initH,
        nullptr, nullptr, hInstance_, this);

    if (!hwnd_) return false;

    UINT winDpi = GetDpiForWindow(hwnd_);
    if (!RecreateSurface(winDpi)) return false;

    pinMgr_.Attach(hwnd_, state_.pinMode);
    AddTrayIcon();

    lastTickMs_ = GetTickCount();
    patrolPauseUntilMs_ = lastTickMs_ + 1200;
    RenderAndPresent();

    // Start low-overhead patrol/anim timer + periodic idle blink check
    UpdateTimers();
    SetTimer(hwnd_, TIMER_IDLE_BLINK, 4500, nullptr);
    SetTimer(hwnd_, TIMER_PIN_CHECK, 3000, nullptr); // keep widget attached to a visible desktop layer
    TrimProcessMemory();
    return true;
}

int WidgetWindow::RunMessageLoop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK WidgetWindow::WndProcStatic(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WidgetWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<WidgetWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<WidgetWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->WndProc(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT WidgetWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == taskbarCreatedMsg_ && taskbarCreatedMsg_ != 0) {
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wParam);
            auto* suggested = reinterpret_cast<const RECT*>(lParam);
            RecreateSurface(newDpi);
            SetWindowPos(
                hwnd_, nullptr,
                suggested->left, suggested->top,
                surfPxW_, surfPxH_,
                SWP_NOZORDER | SWP_NOACTIVATE);
            RenderAndPresent();
            return 0;
        }

        case WM_SYNC_ZORDER: {
            pinMgr_.SyncZOrder(inputFocused_ || editingTaskId_ != 0);
            return 0;
        }

        case WM_WINDOWPOSCHANGING: {
            auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
            if (!(wp->flags & SWP_NOZORDER) && state_.pinMode == PinMode::SmartBottom) {
                if (!pinMgr_.IsDesktopForeground() && !inputFocused_ && editingTaskId_ == 0 && !isDragging_) {
                    wp->hwndInsertAfter = pinMgr_.DesktopInsertAfter(); // above desktop, behind apps
                }
            }
            return 0;
        }

        case WM_ACTIVATE: {
            if (LOWORD(wParam) == WA_INACTIVE) {
                if (inputFocused_) OpenQuickAdd(false);
                if (editingTaskId_ != 0) CommitInlineEdit();
                pinMgr_.SyncZOrder(false);
                TrimProcessMemory();
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            pinMgr_.FocusWidget();
            SetFocus(hwnd_);
            float dx = DipFromPx(GET_X_LPARAM(lParam));
            float dy = DipFromPx(GET_Y_LPARAM(lParam));
            HitRegion hit = HitTest(dx, dy);

            if (editingTaskId_ != 0 && !(hit.kind == HitKind::TaskBody && hit.taskId == editingTaskId_)) {
                CommitInlineEdit();
            }

            switch (hit.kind) {
                case HitKind::PlusButton:
                    avatarPickerOpen_ = false;
                    OpenQuickAdd(!inputFocused_);
                    break;
                case HitKind::AvatarSwitchBtn:
                    OpenQuickAdd(false);
                    avatarPickerOpen_ = !avatarPickerOpen_;
                    RenderAndPresent();
                    break;
                case HitKind::CloseAvatarPickerBtn:
                    avatarPickerOpen_ = false;
                    RenderAndPresent();
                    break;
                case HitKind::AvatarOption:
                    SelectAvatar(static_cast<AvatarKind>(hit.taskId));
                    break;
                case HitKind::QuickAddBox:
                    OpenQuickAdd(true);
                    break;
                case HitKind::MenuButton: {
                    OpenQuickAdd(false);
                    POINT pt{};
                    GetCursorPos(&pt);
                    ShowContextMenu(pt);
                    break;
                }
                case HitKind::TaskCheckbox:
                    OpenQuickAdd(false);
                    ToggleTask(hit.taskId);
                    break;
                case HitKind::TaskPriority:
                    OpenQuickAdd(false);
                    CycleTaskPriority(hit.taskId);
                    break;
                case HitKind::TaskDelete:
                    OpenQuickAdd(false);
                    DeleteTask(hit.taskId);
                    break;
                case HitKind::ClearDefeatedBtn:
                    OpenQuickAdd(false);
                    ClearDefeated();
                    break;
                case HitKind::ToggleDefeatedBtn:
                    OpenQuickAdd(false);
                    state_.defeatedCollapsed = !state_.defeatedCollapsed;
                    SaveAppStateAtomic(state_);
                    RenderAndPresent();
                    break;
                case HitKind::SamuraiSprite:
                    OpenQuickAdd(false);
                    TriggerSamuraiAnim(SamuraiAnim::Slash, L"", GetAvatarBehavior(state_.avatar).clickActionMs);
                    break;
                case HitKind::TaskBody:
                    OpenQuickAdd(false);
                    break;
                case HitKind::DragArea:
                case HitKind::None: {
                    OpenQuickAdd(false);
                    isDragging_ = true;
                    SetCapture(hwnd_);
                    GetCursorPos(&dragStartScreen_);
                    RECT wrc{};
                    GetWindowRect(hwnd_, &wrc);
                    dragStartWin_ = { wrc.left, wrc.top };
                    break;
                }
            }
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            float dx = DipFromPx(GET_X_LPARAM(lParam));
            float dy = DipFromPx(GET_Y_LPARAM(lParam));
            HitRegion hit = HitTest(dx, dy);
            if (hit.kind == HitKind::TaskBody) {
                OpenQuickAdd(false);
                for (const auto& t : state_.tasks) {
                    if (t.id == hit.taskId) {
                        editingTaskId_ = t.id;
                        editText_ = t.title;
                        caretPos_ = editText_.size();
                        caretVisible_ = true;
                        SetTimer(hwnd_, TIMER_CARET, 530, nullptr);
                        RenderAndPresent();
                        break;
                    }
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            float dx = DipFromPx(GET_X_LPARAM(lParam));
            float dy = DipFromPx(GET_Y_LPARAM(lParam));
            HitRegion hit = HitTest(dx, dy);
            if (hit.kind == HitKind::TaskBody || hit.kind == HitKind::TaskPriority) {
                CycleTaskPriority(hit.taskId);
            } else if (hit.kind == HitKind::SamuraiSprite || hit.kind == HitKind::AvatarSwitchBtn) {
                OpenQuickAdd(false);
                avatarPickerOpen_ = !avatarPickerOpen_;
                RenderAndPresent();
            } else {
                POINT pt{};
                GetCursorPos(&pt);
                ShowContextMenu(pt);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (isDragging_) {
                POINT cur{};
                GetCursorPos(&cur);
                int nx = dragStartWin_.x + (cur.x - dragStartScreen_.x);
                int ny = dragStartWin_.y + (cur.y - dragStartScreen_.y);

                // Magnetic snap to top of taskbar & right edge of work area
                HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{ sizeof(MONITORINFO) };
                if (GetMonitorInfoW(mon, &mi)) {
                    int snapBottomY = mi.rcWork.bottom - surfPxH_;
                    if (std::abs(ny - snapBottomY) <= 18) {
                        ny = snapBottomY;
                    }
                    int snapRightX = mi.rcWork.right - surfPxW_ - 8;
                    if (std::abs(nx - snapRightX) <= 16) {
                        nx = snapRightX;
                    }
                }

                if (HWND parent = pinMgr_.RealParent()) {
                    POINT pt{ nx, ny };
                    ScreenToClient(parent, &pt);
                    SetWindowPos(hwnd_, nullptr, pt.x, pt.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                } else {
                    SetWindowPos(hwnd_, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
                return 0;
            }

            TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);

            float dx = DipFromPx(GET_X_LPARAM(lParam));
            float dy = DipFromPx(GET_Y_LPARAM(lParam));
            HitRegion hit = HitTest(dx, dy);
            if (hit.kind != hoverKind_ || hit.taskId != hoverTaskId_) {
                hoverKind_ = hit.kind;
                hoverTaskId_ = hit.taskId;
                RenderAndPresent();
            }
            return 0;
        }

        case WM_MOUSELEAVE: {
            if (hoverKind_ != HitKind::None || hoverTaskId_ != 0) {
                hoverKind_ = HitKind::None;
                hoverTaskId_ = 0;
                RenderAndPresent();
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (isDragging_) {
                isDragging_ = false;
                ReleaseCapture();
                RECT wrc{};
                GetWindowRect(hwnd_, &wrc);
                state_.windowX = wrc.left;
                state_.windowY = wrc.top;
                SaveAppStateAtomic(state_);
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (avatarPickerOpen_) return 0;
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd_, &pt);
            float dx = DipFromPx(pt.x);
            float dy = DipFromPx(pt.y);
            if (PointInRect(dx, dy, defeatedCardRect_)) {
                if (maxDefeatedScrollY_ > 0.0f) {
                    defeatedScrollY_ = std::clamp(defeatedScrollY_ - (delta / 120.0f) * 28.0f, 0.0f, maxDefeatedScrollY_);
                    RenderAndPresent();
                }
            } else if (PointInRect(dx, dy, activeCardRect_)) {
                if (maxActiveScrollY_ > 0.0f) {
                    activeScrollY_ = std::clamp(activeScrollY_ - (delta / 120.0f) * 28.0f, 0.0f, maxActiveScrollY_);
                    RenderAndPresent();
                }
            }
            return 0;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd_, &pt);
                HitRegion hit = HitTest(DipFromPx(pt.x), DipFromPx(pt.y));
                LPCWSTR cursorId = IDC_ARROW;
                if (hit.kind == HitKind::QuickAddBox || (hit.kind == HitKind::TaskBody && editingTaskId_ == hit.taskId)) {
                    cursorId = IDC_IBEAM;
                } else if (hit.kind == HitKind::PlusButton || hit.kind == HitKind::TaskCheckbox ||
                           hit.kind == HitKind::TaskDelete || hit.kind == HitKind::TaskPriority ||
                           hit.kind == HitKind::ClearDefeatedBtn || hit.kind == HitKind::ToggleDefeatedBtn ||
                           hit.kind == HitKind::MenuButton || hit.kind == HitKind::SamuraiSprite ||
                           hit.kind == HitKind::AvatarSwitchBtn || hit.kind == HitKind::CloseAvatarPickerBtn ||
                           hit.kind == HitKind::AvatarOption) {
                    cursorId = IDC_HAND;
                }
                SetCursor(LoadCursorW(nullptr, cursorId));
                return TRUE;
            }
            break;
        }

        case WM_CHAR: {
            HandleTextChar(static_cast<wchar_t>(wParam));
            return 0;
        }

        case WM_KEYDOWN: {
            if (wParam == VK_ESCAPE && avatarPickerOpen_ && !inputFocused_ && editingTaskId_ == 0) {
                avatarPickerOpen_ = false;
                RenderAndPresent();
                return 0;
            }
            HandleTextKeyDown(wParam);
            return 0;
        }

        case WM_TIMER: {
            if (wParam == TIMER_ANIM) {
                OnAnimTick();
            } else if (wParam == TIMER_PIN_CHECK) {
                pinMgr_.EnsurePinned();
            } else if (wParam == TIMER_CARET) {
                caretVisible_ = !caretVisible_;
                RenderAndPresent();
            } else if (wParam == TIMER_IDLE_BLINK) {
                DWORD now = GetTickCount();
                const auto& beh = GetAvatarBehavior(state_.avatar);
                if (!samuraiBurstActive_ && currentAnim_ == SamuraiAnim::Idle && now < patrolPauseUntilMs_) {
                    idleBlinkActive_ = true;
                    currentAnim_ = SamuraiAnim::Idle;
                    // Alternate between blink (frame 2) and each animal's signature idle quirk
                    static int quirkToggle = 0;
                    ++quirkToggle;
                    animFrame_ = (quirkToggle % 2 == 0) ? 2 : beh.idleQuirkFrame;
                    animStartMs_ = now;
                    animDurationMs_ = beh.blinkMs;
                    if ((state_.avatar == AvatarKind::Cat || state_.avatar == AvatarKind::BlackCat) && animFrame_ == 2) {
                        // Cozy cat loaf spawns a tiny rising pink purr heart
                        float cx = samuraiX_ + kSamuraiSize * 0.5f + samuraiDir_ * 14.0f;
                        float cy = kSurfH - 44.0f;
                        particles_.push_back({ cx, cy, samuraiDir_ * 4.0f, -20.0f, 3.4f, 0.0f, 0.85f, D2D1::ColorF(0xFF8AA4, 0.92f), 3 });
                    }
                    UpdateTimers();
                    RenderAndPresent();
                }
                // Trim memory occasionally during patrol pauses
                if (now < patrolPauseUntilMs_) {
                    TrimProcessMemory();
                }
            }
            return 0;
        }

        case WM_TRAY_CALLBACK: {
            UINT ev = LOWORD(lParam);
            if (ev == WM_LBUTTONUP) {
                pinMgr_.FocusWidget();
                OpenQuickAdd(true);
                pinMgr_.SyncZOrder(true);
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                POINT pt{};
                GetCursorPos(&pt);
                ShowContextMenu(pt);
            }
            return 0;
        }

        case WM_COMMAND: {
            UINT cmd = LOWORD(wParam);
            if (cmd >= CMD_AVATAR_BASE && cmd < CMD_AVATAR_BASE + kAvatarCount) {
                SelectAvatar(static_cast<AvatarKind>(cmd - CMD_AVATAR_BASE));
                return 0;
            }
            switch (cmd) {
                case CMD_ADD_TASK:
                    pinMgr_.FocusWidget();
                    avatarPickerOpen_ = false;
                    OpenQuickAdd(true);
                    pinMgr_.SyncZOrder(true);
                    break;
                case CMD_OPEN_AVATAR_PICKER:
                    pinMgr_.FocusWidget();
                    OpenQuickAdd(false);
                    avatarPickerOpen_ = true;
                    pinMgr_.SyncZOrder(true);
                    RenderAndPresent();
                    break;
                case CMD_CLEAR_DEFEATED:
                    ClearDefeated();
                    break;
                case CMD_PIN_SMART:
                    state_.pinMode = PinMode::SmartBottom;
                    pinMgr_.SetMode(state_.pinMode);
                    SaveAppStateAtomic(state_);
                    break;
                case CMD_PIN_WORKERW:
                    if (!DesktopPinManager::IsWorkerWSupported()) break; // would hide the widget
                    state_.pinMode = PinMode::WorkerW;
                    pinMgr_.SetMode(state_.pinMode);
                    SaveAppStateAtomic(state_);
                    break;
                case CMD_RESET_POS:
                    ResetWindowPosition();
                    break;
                case CMD_START_WIN:
                    if (!SetStartWithWindows(!state_.startWithWindows)) {
                        MessageBoxW(hwnd_,
                            L"Could not change the Windows start-up setting.\n"
                            L"Your security software may be blocking it.",
                            L"ChibiDo", MB_OK | MB_ICONWARNING);
                    }
                    state_.startWithWindows = IsStartWithWindowsEnabled(); // reflect what really happened
                    SaveAppStateAtomic(state_);
                    break;
                case CMD_EXIT:
                    exitRequested_ = true;
                    DestroyWindow(hwnd_);
                    break;
            }
            return 0;
        }

        case WM_CLOSE:
            exitRequested_ = true; // user / installer / taskkill asked us to close
            break;                 // DefWindowProc -> DestroyWindow

        case WM_ENDSESSION:
            if (wParam) exitRequested_ = true; // Windows is logging off / shutting down
            break;

        case WM_DESTROY: {
            if (!exitRequested_) {
                // Destroyed as a child of Explorer's desktop window (WorkerW torn down).
                destroyedUnexpectedly_ = true;
            }
            KillTimer(hwnd_, TIMER_ANIM);
            KillTimer(hwnd_, TIMER_CARET);
            KillTimer(hwnd_, TIMER_IDLE_BLINK);
            KillTimer(hwnd_, TIMER_PIN_CHECK);
            RemoveTrayIcon();
            SaveAppStateAtomic(state_);
            PostQuitMessage(0);
            return 0;
        }
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

void WidgetWindow::RenderAndPresent() {
    if (!dcTarget_ || !brush_ || !hwnd_) return;

    hitRegions_.clear();

    dcTarget_->BeginDraw();
    dcTarget_->Clear(D2D1::ColorF(0, 0, 0, 0));

    // 1. Left Column: Either Visual Companion Picker OR Sage-Green Active Quests + Cream Defeated Tasks
    if (avatarPickerOpen_) {
        activeCardRect_ = {};
        defeatedCardRect_ = {};
        DrawAvatarPickerCard(D2D1::RectF(kLeftPad, 16.0f, kLeftPad + kCardW, 342.0f));
    } else {
        // When Defeated Tasks is minimized, Active Quests expands downward to use the freed space.
        float defH = state_.defeatedCollapsed ? 40.0f : 140.0f;
        float defTop = 342.0f - defH;
        float activeBottom = defTop - 14.0f;
        activeCardRect_ = D2D1::RectF(kLeftPad, 16.0f, kLeftPad + kCardW, activeBottom);
        DrawActiveCard(activeCardRect_);

        defeatedCardRect_ = D2D1::RectF(kLeftPad, defTop, kLeftPad + kCardW, 342.0f);
        DrawDefeatedCard(defeatedCardRect_);
    }

    // 2. Right Column: Menu icon + Vertical Flared Bamboo Bar + Percentage Only ("0%") + Avatar Switch Button
    DrawMenuButton(kRightColX, 24.0f);
    DrawVerticalBambooProgress(kRightColX, 44.0f, 248.0f, displayedProgress_);
    DrawAvatarSwitchButton(kRightColX, 340.0f);

    // 3. Bottom Area: Companion walking flush on top of Windows taskbar + raised "+" Button
    DrawSamuraiStage(kSurfH + 2.5f);

    HRESULT hr = dcTarget_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        RecreateSurface(dpi_);
        return;
    }

    RECT wrc{};
    GetWindowRect(hwnd_, &wrc);
    POINT ptDst{ wrc.left, wrc.top };
    if (HWND parent = pinMgr_.RealParent()) {
        ScreenToClient(parent, &ptDst); // child layered windows use parent-client coordinates
    }
    SIZE size{ surfPxW_, surfPxH_ };
    POINT ptSrc{ 0, 0 };
    BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };

    HDC screenDC = GetDC(nullptr);
    UpdateLayeredWindow(hwnd_, screenDC, &ptDst, &size, memDC_, &ptSrc, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screenDC);
}

void WidgetWindow::DrawOutlinedText(
    const wchar_t* text,
    UINT32 len,
    IDWriteTextFormat* fmt,
    const D2D1_RECT_F& rect,
    D2D1_COLOR_F textColor) {
    if (!fmt || !brush_) return;

    brush_->SetColor(D2D1::ColorF(0.98f, 0.97f, 0.94f, 0.65f));
    constexpr float offsets[4][2] = { {-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f} };
    for (const auto& o : offsets) {
        D2D1_RECT_F r = D2D1::RectF(rect.left + o[0], rect.top + o[1], rect.right + o[0], rect.bottom + o[1]);
        dcTarget_->DrawTextW(text, len, fmt, r, brush_);
    }

    brush_->SetColor(textColor);
    dcTarget_->DrawTextW(text, len, fmt, rect, brush_);
}

void WidgetWindow::DrawMenuButton(float cx, float cy) {
    D2D1_RECT_F menuRect = D2D1::RectF(cx - 12.0f, cy - 12.0f, cx + 12.0f, cy + 12.0f);
    hitRegions_.push_back({ menuRect, HitKind::MenuButton, 0 });

    float bgAlpha = (hoverKind_ == HitKind::MenuButton) ? 0.90f : 0.45f;
    brush_->SetColor(D2D1::ColorF(0.95f, 0.93f, 0.88f, bgAlpha));
    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(menuRect, 7.0f, 7.0f), brush_);

    brush_->SetColor(D2D1::ColorF(0x2E2A26, hoverKind_ == HitKind::MenuButton ? 0.95f : 0.72f));
    for (int i = -1; i <= 1; ++i) {
        dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + i * 4.2f), 1.5f, 1.5f), brush_);
    }
}

void WidgetWindow::DrawVerticalBambooProgress(float cx, float yTop, float height, float progress) {
    const auto& theme = GetAvatarTheme(state_.avatar);
    const bool isBamboo = (state_.avatar == AvatarKind::Samurai);
    constexpr int kSegments = 5;
    float segGap = isBamboo ? 4.0f : 5.0f;
    float segH = (height - segGap * (kSegments - 1)) / static_cast<float>(kSegments);
    float endW = 13.0f;
    float midW = 8.5f;
    float clamped = std::clamp(progress, 0.0f, 1.0f);

    // Fill from bottom (yTop + height) upward to yTop
    float bottomY = yTop + height;
    float fillLimitY = bottomY - height * clamped;

    for (int i = 0; i < kSegments; ++i) {
        // Segment 0 is top, Segment kSegments-1 is bottom
        float sy = yTop + i * (segH + segGap);
        float ey = sy + segH;
        float my = (sy + ey) * 0.5f;

        if (isBamboo) {
            ID2D1PathGeometry* geo = nullptr;
            if (SUCCEEDED(d2dFactory_->CreatePathGeometry(&geo))) {
                ID2D1GeometrySink* sink = nullptr;
                if (SUCCEEDED(geo->Open(&sink))) {
                    // Vertical flared bamboo stalk segment: wider at top/bottom joints, pinched in middle
                    sink->BeginFigure(D2D1::Point2F(cx - endW * 0.5f, sy), D2D1_FIGURE_BEGIN_FILLED);
                    sink->AddLine(D2D1::Point2F(cx + endW * 0.5f, sy));
                    sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(
                        D2D1::Point2F(cx + midW * 0.5f, my),
                        D2D1::Point2F(cx + endW * 0.5f, ey)));
                    sink->AddLine(D2D1::Point2F(cx - endW * 0.5f, ey));
                    sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(
                        D2D1::Point2F(cx - midW * 0.5f, my),
                        D2D1::Point2F(cx - endW * 0.5f, sy)));
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    sink->Release();
                }

                brush_->SetColor(D2D1::ColorF(theme.gaugeTrack, 0.94f));
                dcTarget_->FillGeometry(geo, brush_);

                if (fillLimitY < ey) {
                    float clipTop = std::max(sy - 2.0f, fillLimitY);
                    dcTarget_->PushAxisAlignedClip(
                        D2D1::RectF(cx - endW, clipTop, cx + endW, ey + 2.0f),
                        D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    brush_->SetColor(D2D1::ColorF(theme.gaugeFill));
                    dcTarget_->FillGeometry(geo, brush_);
                    brush_->SetColor(D2D1::ColorF(theme.gaugeHighlight));
                    dcTarget_->DrawLine(
                        D2D1::Point2F(cx - 1.5f, sy + 3.0f),
                        D2D1::Point2F(cx - 1.5f, ey - 3.0f),
                        brush_, 2.4f);
                    dcTarget_->PopAxisAlignedClip();
                }

                brush_->SetColor(D2D1::ColorF(0x23201D));
                dcTarget_->DrawGeometry(geo, brush_, 1.4f);
                geo->Release();
            }

            // Horizontal bamboo joint collar between vertical segments
            if (i < kSegments - 1) {
                float jy = ey + segGap * 0.5f;
                D2D1_ROUNDED_RECT joint = D2D1::RoundedRect(
                    D2D1::RectF(cx - endW * 0.5f - 1.2f, jy - 2.1f, cx + endW * 0.5f + 1.2f, jy + 2.1f),
                    1.5f, 1.5f);
                brush_->SetColor(D2D1::ColorF(theme.gaugeJoint, 0.96f));
                dcTarget_->FillRoundedRectangle(joint, brush_);
                brush_->SetColor(D2D1::ColorF(0x23201D));
                dcTarget_->DrawRoundedRectangle(joint, brush_, 1.2f);
            }
        } else {
            // Simple, clean hand-inked pill segments themed to the companion
            D2D1_RECT_F segRc = D2D1::RectF(cx - 5.5f, sy, cx + 5.5f, ey);
            D2D1_ROUNDED_RECT segRr = D2D1::RoundedRect(segRc, 5.5f, 5.5f);

            brush_->SetColor(D2D1::ColorF(theme.gaugeTrack, 0.94f));
            dcTarget_->FillRoundedRectangle(segRr, brush_);

            if (fillLimitY < ey) {
                float clipTop = std::max(sy - 1.0f, fillLimitY);
                dcTarget_->PushAxisAlignedClip(
                    D2D1::RectF(cx - 7.0f, clipTop, cx + 7.0f, ey + 1.0f),
                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                brush_->SetColor(D2D1::ColorF(theme.gaugeFill));
                dcTarget_->FillRoundedRectangle(segRr, brush_);
                brush_->SetColor(D2D1::ColorF(theme.gaugeHighlight));
                dcTarget_->DrawLine(
                    D2D1::Point2F(cx - 1.8f, sy + 4.0f),
                    D2D1::Point2F(cx - 1.8f, ey - 4.0f),
                    brush_, 2.0f);
                dcTarget_->PopAxisAlignedClip();
            }

            brush_->SetColor(D2D1::ColorF(0x23201D));
            dcTarget_->DrawRoundedRectangle(segRr, brush_, 1.4f);
        }
    }

    // Percentage ONLY ("0%", "45%", "100%") centered cleanly below the vertical bamboo bar
    int pct = static_cast<int>(std::round(clamped * 100.0f));
    wchar_t pctText[16]{};
    std::swprintf(pctText, 16, L"%d%%", pct);
    if (fmtPercent_) {
        DrawOutlinedText(
            pctText,
            static_cast<UINT32>(std::wcslen(pctText)),
            fmtPercent_,
            D2D1::RectF(cx - 24.0f, bottomY + 6.0f, cx + 24.0f, bottomY + 26.0f),
            D2D1::ColorF(0x201E1C));
    }
}

void WidgetWindow::DrawHandDrawnCard(const D2D1_RECT_F& rect, D2D1_COLOR_F fillColor) {
    for (int i = 3; i >= 1; --i) {
        float sp = static_cast<float>(i) * 1.8f;
        float a = 0.045f * static_cast<float>(4 - i);
        brush_->SetColor(D2D1::ColorF(0.06f, 0.08f, 0.06f, a));
        dcTarget_->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(rect.left - sp * 0.3f, rect.top + sp * 0.5f, rect.right + sp * 0.3f, rect.bottom + sp * 0.8f), 14.0f, 14.0f),
            brush_);
    }

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 13.0f, 13.0f);
    brush_->SetColor(fillColor);
    dcTarget_->FillRoundedRectangle(rr, brush_);

    brush_->SetColor(D2D1::ColorF(0x23201D));
    dcTarget_->DrawRoundedRectangle(rr, brush_, 1.8f);

    // Subtle hand-inked comic inner corner tick marks
    dcTarget_->DrawLine(D2D1::Point2F(rect.left + 12.0f, rect.top + 3.0f), D2D1::Point2F(rect.left + 28.0f, rect.top + 3.0f), brush_, 0.9f);
    dcTarget_->DrawLine(D2D1::Point2F(rect.right - 28.0f, rect.bottom - 3.0f), D2D1::Point2F(rect.right - 12.0f, rect.bottom - 3.0f), brush_, 0.9f);
    dcTarget_->DrawLine(D2D1::Point2F(rect.left + 4.5f, rect.top + 12.0f), D2D1::Point2F(rect.left + 4.5f, rect.top + 20.0f), brush_, 0.8f);
    dcTarget_->DrawLine(D2D1::Point2F(rect.right - 4.5f, rect.bottom - 20.0f), D2D1::Point2F(rect.right - 4.5f, rect.bottom - 12.0f), brush_, 0.8f);
}

void WidgetWindow::DrawThemeBadge(float cx, float cy) {
    const auto& theme = GetAvatarTheme(state_.avatar);
    brush_->SetColor(D2D1::ColorF(theme.gaugeFill));

    switch (state_.avatar) {
        case AvatarKind::Samurai: {
            // Simple diamond crest
            dcTarget_->DrawLine(D2D1::Point2F(cx, cy - 5.5f), D2D1::Point2F(cx + 5.0f, cy), brush_, 1.7f);
            dcTarget_->DrawLine(D2D1::Point2F(cx + 5.0f, cy), D2D1::Point2F(cx, cy + 5.5f), brush_, 1.7f);
            dcTarget_->DrawLine(D2D1::Point2F(cx, cy + 5.5f), D2D1::Point2F(cx - 5.0f, cy), brush_, 1.7f);
            dcTarget_->DrawLine(D2D1::Point2F(cx - 5.0f, cy), D2D1::Point2F(cx, cy - 5.5f), brush_, 1.7f);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.8f, 1.8f), brush_);
            break;
        }
        case AvatarKind::Cat: {
            // Simple minimalist 3-toe kitty paw print
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 2.0f), 3.6f, 2.8f), brush_);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 3.8f, cy - 2.4f), 1.5f, 1.8f), brush_);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 4.2f), 1.5f, 1.8f), brush_);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 3.8f, cy - 2.4f), 1.5f, 1.8f), brush_);
            break;
        }
        case AvatarKind::BlackCat: {
            // Simple crescent moon + tiny gold star
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 0.5f, cy), 5.0f, 5.0f), brush_);
            brush_->SetColor(D2D1::ColorF(theme.activeBg));
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 2.2f, cy - 1.2f), 4.0f, 4.0f), brush_);
            brush_->SetColor(D2D1::ColorF(theme.gaugeHighlight));
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 4.2f, cy - 2.8f), 1.6f, 1.6f), brush_);
            break;
        }
        case AvatarKind::Dog: {
            // Simple dog bone
            dcTarget_->DrawLine(D2D1::Point2F(cx - 4.0f, cy), D2D1::Point2F(cx + 4.0f, cy), brush_, 2.4f);
            for (float sx : {-4.2f, 4.2f}) {
                dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + sx, cy - 1.6f), 1.8f, 1.8f), brush_);
                dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + sx, cy + 1.6f), 1.8f, 1.8f), brush_);
            }
            break;
        }
        case AvatarKind::Rabbit: {
            // Simple 4-leaf clover
            for (float dx : {-2.2f, 2.2f}) {
                for (float dy : {-2.2f, 2.2f}) {
                    dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + dx, cy + dy), 2.3f, 2.3f), brush_);
                }
            }
            break;
        }
    }
}

void WidgetWindow::DrawCountPill(float rightX, float topY, size_t count, D2D1_COLOR_F bgColor) {
    wchar_t num[16]{};
    std::swprintf(num, 16, L"%zu", count);
    float pillW = (count >= 100) ? 30.0f : (count >= 10 ? 24.0f : 20.0f);
    D2D1_RECT_F r = D2D1::RectF(rightX - pillW, topY, rightX, topY + 20.0f);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 7.0f, 7.0f);

    brush_->SetColor(bgColor);
    dcTarget_->FillRoundedRectangle(rr, brush_);
    brush_->SetColor(D2D1::ColorF(0x23201D, 0.85f));
    dcTarget_->DrawRoundedRectangle(rr, brush_, 1.2f);
    if (fmtSmall_) {
        brush_->SetColor(D2D1::ColorF(0x211E1B));
        dcTarget_->DrawTextW(num, static_cast<UINT32>(std::wcslen(num)), fmtSmall_, r, brush_);
    }
}

void WidgetWindow::DrawMinimizeToggle(float rightX, float topY, bool collapsed) {
    D2D1_RECT_F r = D2D1::RectF(rightX - 20.0f, topY, rightX, topY + 20.0f);
    hitRegions_.push_back({ r, HitKind::ToggleDefeatedBtn, 0 });

    bool hovered = (hoverKind_ == HitKind::ToggleDefeatedBtn);
    brush_->SetColor(D2D1::ColorF(hovered ? 0xD6CFBC : 0xE3DDD0));
    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), brush_);
    brush_->SetColor(D2D1::ColorF(0x23201D, 0.85f));
    dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), brush_, 1.1f);

    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    brush_->SetColor(D2D1::ColorF(0x211E1B));
    dcTarget_->DrawLine(D2D1::Point2F(cx - 4.5f, cy), D2D1::Point2F(cx + 4.5f, cy), brush_, 1.6f);
    if (collapsed) {
        dcTarget_->DrawLine(D2D1::Point2F(cx, cy - 4.5f), D2D1::Point2F(cx, cy + 4.5f), brush_, 1.6f);
    }
}

float WidgetWindow::MeasureTaskHeight(const std::wstring& text, float maxWidth) const {
    if (!dwriteFactory_ || !fmtBody_ || maxWidth <= 10.0f) return 27.0f;
    IDWriteTextLayout* layout = nullptr;
    float textH = 18.0f;
    if (SUCCEEDED(dwriteFactory_->CreateTextLayout(
            text.c_str(), static_cast<UINT32>(text.size()), fmtBody_,
            maxWidth, 400.0f, &layout))) {
        DWRITE_TEXT_METRICS tm{};
        if (SUCCEEDED(layout->GetMetrics(&tm))) {
            textH = tm.height;
        }
        layout->Release();
    }
    return std::max(27.0f, std::ceil(textH) + 9.0f);
}

void WidgetWindow::DrawActiveCard(const D2D1_RECT_F& rect) {
    const auto& theme = GetAvatarTheme(state_.avatar);
    DrawHandDrawnCard(rect, D2D1::ColorF(theme.activeBg, 0.95f));
    hitRegions_.push_back({ rect, HitKind::DragArea, 0 });

    std::vector<const TaskItem*> active;
    for (const auto& t : state_.tasks) {
        if (!t.done) active.push_back(&t);
    }
    std::stable_sort(active.begin(), active.end(), [](const TaskItem* a, const TaskItem* b) {
        return static_cast<int>(a->priority) > static_cast<int>(b->priority);
    });

    float padX = 14.0f;
    float innerLeft = rect.left + padX;
    float innerRight = rect.right - padX;
    float headerY = rect.top + 10.0f;

    DrawThemeBadge(innerLeft + 6.0f, headerY + 11.0f);
    if (fmtSection_) {
        brush_->SetColor(D2D1::ColorF(0x211E1B));
        dcTarget_->DrawTextW(
            theme.activeHeader,
            static_cast<UINT32>(std::wcslen(theme.activeHeader)),
            fmtSection_,
            D2D1::RectF(innerLeft + 18.0f, headerY, innerRight - 36.0f, headerY + 22.0f),
            brush_);
    }
    DrawCountPill(innerRight, headerY + 1.0f, active.size(), D2D1::ColorF(theme.activePill));

    float listTop = headerY + 26.0f;
    float listBottom = rect.bottom - 10.0f;

    if (inputFocused_) {
        D2D1_RECT_F inputRect = D2D1::RectF(innerLeft, listTop, innerRight, listTop + 28.0f);
        hitRegions_.push_back({ inputRect, HitKind::QuickAddBox, 0 });

        brush_->SetColor(D2D1::ColorF(0xFAF8F2));
        dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(inputRect, 7.0f, 7.0f), brush_);
        brush_->SetColor(D2D1::ColorF(0x211E1B));
        dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(inputRect, 7.0f, 7.0f), brush_, 1.5f);

        D2D1_RECT_F textRect = D2D1::RectF(inputRect.left + 9.0f, inputRect.top, inputRect.right - 8.0f, inputRect.bottom);
        float boxInnerW = textRect.right - textRect.left;
        if (fmtInput_) {
            dcTarget_->PushAxisAlignedClip(textRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (inputText_.empty()) {
                brush_->SetColor(D2D1::ColorF(0x525A4E));
                dcTarget_->DrawTextW(
                    theme.placeholderText,
                    static_cast<UINT32>(std::wcslen(theme.placeholderText)),
                    fmtInput_,
                    textRect,
                    brush_);
                if (caretVisible_) {
                    brush_->SetColor(D2D1::ColorF(0x211E1B));
                    dcTarget_->DrawLine(
                        D2D1::Point2F(textRect.left, inputRect.top + 6.0f),
                        D2D1::Point2F(textRect.left, inputRect.bottom - 6.0f),
                        brush_, 1.4f);
                }
            } else {
                float scrollX = 0.0f;
                float caretX = 0.0f;
                IDWriteTextLayout* layout = nullptr;
                if (SUCCEEDED(dwriteFactory_->CreateTextLayout(
                        inputText_.c_str(), static_cast<UINT32>(inputText_.size()), fmtInput_, 2000.0f, 28.0f, &layout))) {
                    DWRITE_HIT_TEST_METRICS m{};
                    float cy = 0.0f;
                    layout->HitTestTextPosition(static_cast<UINT32>(caretPos_), FALSE, &caretX, &cy, &m);
                    if (caretX > boxInnerW - 4.0f) {
                        scrollX = caretX - (boxInnerW - 4.0f);
                    }
                    layout->Release();
                }
                D2D1_RECT_F scrolledRect = D2D1::RectF(textRect.left - scrollX, textRect.top, textRect.right + 2000.0f, textRect.bottom);
                brush_->SetColor(D2D1::ColorF(0x211E1B));
                dcTarget_->DrawTextW(inputText_.c_str(), static_cast<UINT32>(inputText_.size()), fmtInput_, scrolledRect, brush_);
                if (caretVisible_) {
                    dcTarget_->DrawLine(
                        D2D1::Point2F(textRect.left - scrollX + caretX, inputRect.top + 6.0f),
                        D2D1::Point2F(textRect.left - scrollX + caretX, inputRect.bottom - 6.0f),
                        brush_, 1.4f);
                }
            }
            dcTarget_->PopAxisAlignedClip();
        }
        listTop += 34.0f;
    }

    // Pre-compute dynamic wrapped height for every active task
    std::vector<float> rowHeights;
    rowHeights.reserve(active.size());
    float contentH = 0.0f;
    if (active.empty()) {
        contentH = 27.0f;
    } else {
        for (const auto* task : active) {
            float textLeft = innerLeft + ((task->priority != Priority::Normal || hoverTaskId_ == task->id) ? 34.0f : 24.0f);
            float textRight = innerRight - ((hoverTaskId_ == task->id) ? 20.0f : 2.0f);
            float h = MeasureTaskHeight(task->title, textRight - textLeft);
            rowHeights.push_back(h);
            contentH += h;
        }
    }

    float viewH = std::max(24.0f, listBottom - listTop);
    maxActiveScrollY_ = std::max(0.0f, contentH - viewH);
    activeScrollY_ = std::clamp(activeScrollY_, 0.0f, maxActiveScrollY_);

    dcTarget_->PushAxisAlignedClip(D2D1::RectF(rect.left + 4.0f, listTop, rect.right - 4.0f, listBottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float curY = listTop - activeScrollY_;
    if (active.empty()) {
        if (fmtBody_) {
            brush_->SetColor(D2D1::ColorF(0x211E1B));
            dcTarget_->DrawTextW(
                theme.emptyActiveText,
                static_cast<UINT32>(std::wcslen(theme.emptyActiveText)),
                fmtBody_,
                D2D1::RectF(innerLeft, curY + 4.0f, innerRight, curY + 27.0f),
                brush_);
        }
    } else {
        for (size_t idx = 0; idx < active.size(); ++idx) {
            const auto* task = active[idx];
            float rowH = rowHeights[idx];
            D2D1_RECT_F rowRect = D2D1::RectF(innerLeft - 4.0f, curY, innerRight + 4.0f, curY + rowH - 2.0f);
            bool visible = rowRect.bottom >= listTop && rowRect.top <= listBottom;
            bool isHovered = (hoverTaskId_ == task->id);

            if (isHovered) {
                brush_->SetColor(D2D1::ColorF(theme.activeHover, 0.85f));
                dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(rowRect, 6.0f, 6.0f), brush_);
            }

            D2D1_RECT_F cbRect = D2D1::RectF(innerLeft + 1.0f, curY + 5.0f, innerLeft + 17.0f, curY + 21.0f);
            if (visible) {
                hitRegions_.push_back({ D2D1::RectF(innerLeft - 2.0f, curY, innerLeft + 22.0f, curY + rowH), HitKind::TaskCheckbox, task->id });
            }

            brush_->SetColor(D2D1::ColorF(0xF5F3EC));
            dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(cbRect, 3.0f, 3.0f), brush_);
            brush_->SetColor(D2D1::ColorF(0x211E1B));
            dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(cbRect, 3.0f, 3.0f), brush_, 1.4f);

            float textLeft = innerLeft + 24.0f;
            if (visible) {
                hitRegions_.push_back({ D2D1::RectF(innerLeft + 20.0f, curY + 4.0f, innerLeft + 34.0f, curY + 22.0f), HitKind::TaskPriority, task->id });
            }
            if (task->priority != Priority::Normal) {
                brush_->SetColor((task->priority == Priority::Urgent) ? D2D1::ColorF(0xC63628) : D2D1::ColorF(0xD98A1A));
                dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(innerLeft + 26.0f, curY + 13.0f), 3.2f, 3.2f), brush_);
                textLeft = innerLeft + 34.0f;
            } else if (isHovered) {
                brush_->SetColor(D2D1::ColorF(0x525A4E));
                dcTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(innerLeft + 26.0f, curY + 13.0f), 2.7f, 2.7f), brush_, 1.0f);
                textLeft = innerLeft + 34.0f;
            }

            float textRight = innerRight - (isHovered ? 20.0f : 2.0f);
            if (isHovered && visible) {
                D2D1_RECT_F delRect = D2D1::RectF(innerRight - 18.0f, curY + 4.0f, innerRight, curY + 22.0f);
                hitRegions_.push_back({ delRect, HitKind::TaskDelete, task->id });
                brush_->SetColor((hoverKind_ == HitKind::TaskDelete) ? D2D1::ColorF(0xB93829) : D2D1::ColorF(0x525A4E));
                float cx = (delRect.left + delRect.right) * 0.5f;
                float cy = (delRect.top + delRect.bottom) * 0.5f;
                dcTarget_->DrawLine(D2D1::Point2F(cx - 3.8f, cy - 3.8f), D2D1::Point2F(cx + 3.8f, cy + 3.8f), brush_, 1.5f);
                dcTarget_->DrawLine(D2D1::Point2F(cx + 3.8f, cy - 3.8f), D2D1::Point2F(cx - 3.8f, cy + 3.8f), brush_, 1.5f);
            }

            D2D1_RECT_F titleRect = D2D1::RectF(textLeft, curY + 4.0f, textRight, curY + rowH - 3.0f);
            if (visible) {
                hitRegions_.push_back({ D2D1::RectF(textLeft, curY, textRight, curY + rowH), HitKind::TaskBody, task->id });
            }

            if (editingTaskId_ == task->id && fmtBody_) {
                D2D1_RECT_F editBox = D2D1::RectF(textLeft, curY + 2.0f, textRight, curY + rowH - 2.0f);
                brush_->SetColor(D2D1::ColorF(0xFFFFFF));
                dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(editBox, 4.0f, 4.0f), brush_);
                brush_->SetColor(D2D1::ColorF(0xB93829));
                dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(editBox, 4.0f, 4.0f), brush_, 1.2f);
                D2D1_RECT_F innerEdit = D2D1::RectF(editBox.left + 4.0f, editBox.top + 2.0f, editBox.right - 4.0f, editBox.bottom - 2.0f);
                brush_->SetColor(D2D1::ColorF(0x211E1B));
                dcTarget_->DrawTextW(editText_.c_str(), static_cast<UINT32>(editText_.size()), fmtBody_, innerEdit, brush_);
                if (caretVisible_) {
                    IDWriteTextLayout* layout = nullptr;
                    if (SUCCEEDED(dwriteFactory_->CreateTextLayout(
                            editText_.c_str(), static_cast<UINT32>(editText_.size()), fmtBody_,
                            innerEdit.right - innerEdit.left, rowH, &layout))) {
                        DWRITE_HIT_TEST_METRICS m{};
                        float cx = 0.0f, cy = 0.0f;
                        layout->HitTestTextPosition(static_cast<UINT32>(caretPos_), FALSE, &cx, &cy, &m);
                        dcTarget_->DrawLine(
                            D2D1::Point2F(innerEdit.left + cx, innerEdit.top + cy + 1.0f),
                            D2D1::Point2F(innerEdit.left + cx, innerEdit.top + cy + m.height - 1.0f),
                            brush_, 1.4f);
                        layout->Release();
                    }
                }
            } else if (fmtBody_) {
                brush_->SetColor(D2D1::ColorF(0x211E1B));
                dcTarget_->DrawTextW(task->title.c_str(), static_cast<UINT32>(task->title.size()), fmtBody_, titleRect, brush_);
            }

            curY += rowH;
        }
    }

    dcTarget_->PopAxisAlignedClip();
}

void WidgetWindow::DrawDefeatedCard(const D2D1_RECT_F& rect) {
    const auto& theme = GetAvatarTheme(state_.avatar);
    DrawHandDrawnCard(rect, D2D1::ColorF(theme.doneBg, 0.95f));
    hitRegions_.push_back({ rect, HitKind::DragArea, 0 });

    float padX = 14.0f;
    float innerLeft = rect.left + padX;
    float innerRight = rect.right - padX;
    float headerY = rect.top + 10.0f;

    std::vector<const TaskItem*> defeated;
    for (const auto& t : state_.tasks) {
        if (t.done) defeated.push_back(&t);
    }

    D2D1_RECT_F hdrRect = D2D1::RectF(innerLeft, headerY, innerRight - 50.0f, headerY + 22.0f);
    hitRegions_.push_back({ hdrRect, HitKind::ToggleDefeatedBtn, 0 });

    if (fmtSection_) {
        brush_->SetColor(D2D1::ColorF(0x211E1B));
        dcTarget_->DrawTextW(
            theme.doneHeader,
            static_cast<UINT32>(std::wcslen(theme.doneHeader)),
            fmtSection_,
            hdrRect,
            brush_);
    }
    DrawCountPill(innerRight - 24.0f, headerY + 1.0f, defeated.size(), D2D1::ColorF(theme.donePill));
    DrawMinimizeToggle(innerRight, headerY + 1.0f, state_.defeatedCollapsed);

    if (!state_.defeatedCollapsed) {
        float listTop = headerY + 26.0f;
        float listBottom = rect.bottom - (defeated.empty() ? 10.0f : 30.0f);

        std::vector<float> rowHeights;
        rowHeights.reserve(defeated.size());
        float contentH = 0.0f;
        if (defeated.empty()) {
            contentH = 26.0f;
        } else {
            for (const auto* task : defeated) {
                float textRight = innerRight - ((hoverTaskId_ == task->id) ? 20.0f : 2.0f);
                float h = MeasureTaskHeight(task->title, textRight - (innerLeft + 24.0f));
                rowHeights.push_back(h);
                contentH += h;
            }
        }

        float viewH = std::max(24.0f, listBottom - listTop);
        maxDefeatedScrollY_ = std::max(0.0f, contentH - viewH);
        defeatedScrollY_ = std::clamp(defeatedScrollY_, 0.0f, maxDefeatedScrollY_);

        dcTarget_->PushAxisAlignedClip(D2D1::RectF(rect.left + 4.0f, listTop, rect.right - 4.0f, listBottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        float curY = listTop - defeatedScrollY_;
        if (defeated.empty()) {
            if (fmtBody_) {
                static constexpr wchar_t kEmpty[] = L"No defeated tasks yet";
                brush_->SetColor(D2D1::ColorF(0x787166));
                dcTarget_->DrawTextW(kEmpty, 21, fmtBody_, D2D1::RectF(innerLeft, curY + 4.0f, innerRight, curY + 26.0f), brush_);
            }
        } else {
            for (size_t idx = 0; idx < defeated.size(); ++idx) {
                const auto* task = defeated[idx];
                float rowH = rowHeights[idx];
                D2D1_RECT_F rowRect = D2D1::RectF(innerLeft - 4.0f, curY, innerRight + 4.0f, curY + rowH - 2.0f);
                bool visible = rowRect.bottom >= listTop && rowRect.top <= listBottom;
                bool isHovered = (hoverTaskId_ == task->id);

                if (isHovered) {
                    brush_->SetColor(D2D1::ColorF(theme.doneHover));
                    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(rowRect, 6.0f, 6.0f), brush_);
                }

                D2D1_RECT_F cbRect = D2D1::RectF(innerLeft + 1.0f, curY + 5.0f, innerLeft + 17.0f, curY + 21.0f);
                if (visible) {
                    hitRegions_.push_back({ D2D1::RectF(innerLeft - 2.0f, curY, innerLeft + 22.0f, curY + rowH), HitKind::TaskCheckbox, task->id });
                }

                brush_->SetColor(D2D1::ColorF(0xDCD6C4));
                dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(cbRect, 3.0f, 3.0f), brush_);
                brush_->SetColor(D2D1::ColorF(0x787166));
                dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(cbRect, 3.0f, 3.0f), brush_, 1.3f);
                brush_->SetColor(D2D1::ColorF(0x211E1B));
                dcTarget_->DrawLine(D2D1::Point2F(cbRect.left + 3.5f, cbRect.top + 8.0f), D2D1::Point2F(cbRect.left + 7.2f, cbRect.bottom - 3.8f), brush_, 1.8f);
                dcTarget_->DrawLine(D2D1::Point2F(cbRect.left + 7.2f, cbRect.bottom - 3.8f), D2D1::Point2F(cbRect.right - 2.5f, cbRect.top + 3.5f), brush_, 1.8f);

                float textRight = innerRight - (isHovered ? 20.0f : 2.0f);
                if (isHovered && visible) {
                    D2D1_RECT_F delRect = D2D1::RectF(innerRight - 18.0f, curY + 4.0f, innerRight, curY + 22.0f);
                    hitRegions_.push_back({ delRect, HitKind::TaskDelete, task->id });
                    brush_->SetColor((hoverKind_ == HitKind::TaskDelete) ? D2D1::ColorF(0xB93829) : D2D1::ColorF(0x787166));
                    float cx = (delRect.left + delRect.right) * 0.5f;
                    float cy = (delRect.top + delRect.bottom) * 0.5f;
                    dcTarget_->DrawLine(D2D1::Point2F(cx - 3.8f, cy - 3.8f), D2D1::Point2F(cx + 3.8f, cy + 3.8f), brush_, 1.5f);
                    dcTarget_->DrawLine(D2D1::Point2F(cx + 3.8f, cy - 3.8f), D2D1::Point2F(cx - 3.8f, cy + 3.8f), brush_, 1.5f);
                }

                D2D1_RECT_F titleRect = D2D1::RectF(innerLeft + 24.0f, curY + 4.0f, textRight, curY + rowH - 3.0f);
                if (visible) {
                    hitRegions_.push_back({ D2D1::RectF(innerLeft + 24.0f, curY, textRight, curY + rowH), HitKind::TaskBody, task->id });
                }
                if (fmtBody_) {
                    brush_->SetColor(D2D1::ColorF(0x787166));
                    dcTarget_->DrawTextW(task->title.c_str(), static_cast<UINT32>(task->title.size()), fmtBody_, titleRect, brush_);

                    IDWriteTextLayout* layout = nullptr;
                    if (SUCCEEDED(dwriteFactory_->CreateTextLayout(
                            task->title.c_str(), static_cast<UINT32>(task->title.size()), fmtBody_,
                            titleRect.right - titleRect.left, rowH, &layout))) {
                        UINT32 lineCount = 0;
                        layout->GetLineMetrics(nullptr, 0, &lineCount);
                        if (lineCount > 0) {
                            std::vector<DWRITE_LINE_METRICS> lines(lineCount);
                            if (SUCCEEDED(layout->GetLineMetrics(lines.data(), lineCount, &lineCount))) {
                                UINT32 pos = 0;
                                float lineTop = titleRect.top;
                                for (UINT32 i = 0; i < lineCount; ++i) {
                                    UINT32 lenNoWs = lines[i].length > lines[i].trailingWhitespaceLength
                                        ? (lines[i].length - lines[i].trailingWhitespaceLength)
                                        : lines[i].length;
                                    if (lenNoWs > 0) {
                                        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
                                        DWRITE_HIT_TEST_METRICS m0{}, m1{};
                                        layout->HitTestTextPosition(pos, FALSE, &x0, &y0, &m0);
                                        layout->HitTestTextPosition(pos + lenNoWs - 1, TRUE, &x1, &y1, &m1);
                                        float sy = lineTop + lines[i].height * 0.54f;
                                        dcTarget_->DrawLine(
                                            D2D1::Point2F(titleRect.left + x0, sy),
                                            D2D1::Point2F(std::min(titleRect.right, titleRect.left + x1), sy),
                                            brush_, 1.2f);
                                    }
                                    pos += lines[i].length;
                                    lineTop += lines[i].height;
                                }
                            }
                        }
                        layout->Release();
                    }
                }

                curY += rowH;
            }
        }
        dcTarget_->PopAxisAlignedClip();

        if (!defeated.empty()) {
            D2D1_RECT_F clearBtn = D2D1::RectF(innerRight - 96.0f, rect.bottom - 26.0f, innerRight, rect.bottom - 7.0f);
            hitRegions_.push_back({ clearBtn, HitKind::ClearDefeatedBtn, 0 });
            brush_->SetColor(D2D1::ColorF(hoverKind_ == HitKind::ClearDefeatedBtn ? 0xDCD5C2 : 0xE5DFCE));
            dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(clearBtn, 6.0f, 6.0f), brush_);
            brush_->SetColor(D2D1::ColorF(0x787166));
            dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(clearBtn, 6.0f, 6.0f), brush_, 1.0f);
            if (fmtSmall_) {
                static constexpr wchar_t kClear[] = L"CLEAR ALL";
                brush_->SetColor(D2D1::ColorF(0x211E1B));
                dcTarget_->DrawTextW(kClear, 9, fmtSmall_, clearBtn, brush_);
            }
        }
    }
}

void WidgetWindow::DrawAvatarSwitchButton(float cx, float cy) {
    float r = 13.5f;
    D2D1_RECT_F btnRect = D2D1::RectF(cx - r, cy - r, cx + r, cy + r);
    hitRegions_.push_back({ btnRect, HitKind::AvatarSwitchBtn, 0 });

    const auto& theme = GetAvatarTheme(state_.avatar);
    bool hovered = (hoverKind_ == HitKind::AvatarSwitchBtn);
    brush_->SetColor(D2D1::ColorF(0.08f, 0.08f, 0.08f, 0.22f));
    dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + 2.0f), r + 0.5f, r + 0.5f), brush_);

    brush_->SetColor(D2D1::ColorF(avatarPickerOpen_ ? theme.activeBg : (hovered ? 0xF5F1E3 : theme.plusTint), 0.97f));
    dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush_);

    // Draw tiny portrait preview of the active companion inside the circle
    D2D1_RECT_F iconRect = D2D1::RectF(cx - 11.0f, cy - 11.0f, cx + 11.0f, cy + 11.0f);
    samurai_.DrawAvatar(dcTarget_, state_.avatar, iconRect, SamuraiAnim::Idle, 0, 0.0f, false, 0.0f, false);

    brush_->SetColor(D2D1::ColorF(0x211E1B));
    dcTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush_, 1.8f);
}

void WidgetWindow::DrawAvatarPickerCard(const D2D1_RECT_F& rect) {
    DrawHandDrawnCard(rect, D2D1::ColorF(0xECE7D7, 0.96f));
    hitRegions_.push_back({ rect, HitKind::DragArea, 0 });

    float padX = 14.0f;
    float innerLeft = rect.left + padX;
    float innerRight = rect.right - padX;
    float headerY = rect.top + 10.0f;

    if (fmtSection_) {
        static constexpr wchar_t kHdr[] = L"CHOOSE COMPANION";
        brush_->SetColor(D2D1::ColorF(0x211E1B));
        dcTarget_->DrawTextW(kHdr, 16, fmtSection_, D2D1::RectF(innerLeft, headerY, innerRight - 28.0f, headerY + 22.0f), brush_);
    }

    // Close button ("X")
    D2D1_RECT_F closeRect = D2D1::RectF(innerRight - 20.0f, headerY + 1.0f, innerRight, headerY + 21.0f);
    hitRegions_.push_back({ closeRect, HitKind::CloseAvatarPickerBtn, 0 });
    bool closeHovered = (hoverKind_ == HitKind::CloseAvatarPickerBtn);
    brush_->SetColor(D2D1::ColorF(closeHovered ? 0xD6CFBC : 0xE3DDD0));
    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 6.0f, 6.0f), brush_);
    brush_->SetColor(D2D1::ColorF(0x23201D, 0.85f));
    dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(closeRect, 6.0f, 6.0f), brush_, 1.1f);
    float ccx = (closeRect.left + closeRect.right) * 0.5f;
    float ccy = (closeRect.top + closeRect.bottom) * 0.5f;
    brush_->SetColor(D2D1::ColorF(closeHovered ? 0xB93829 : 0x211E1B));
    dcTarget_->DrawLine(D2D1::Point2F(ccx - 4.0f, ccy - 4.0f), D2D1::Point2F(ccx + 4.0f, ccy + 4.0f), brush_, 1.6f);
    dcTarget_->DrawLine(D2D1::Point2F(ccx + 4.0f, ccy - 4.0f), D2D1::Point2F(ccx - 4.0f, ccy + 4.0f), brush_, 1.6f);

    // 5 companion tiles: 3 on top row, 2 centered on bottom row
    constexpr float tileW = 84.0f;
    constexpr float tileH = 124.0f;
    constexpr float gapX = 12.0f;
    constexpr float gapY = 12.0f;
    float topRowY = headerY + 34.0f;
    float botRowY = topRowY + tileH + gapY;
    float botStartX = innerLeft + ((innerRight - innerLeft) - (2.0f * tileW + gapX)) * 0.5f;

    for (size_t i = 0; i < kAvatarCount; ++i) {
        AvatarKind kind = static_cast<AvatarKind>(i);
        float tx = (i < 3) ? (innerLeft + static_cast<float>(i) * (tileW + gapX))
                           : (botStartX + static_cast<float>(i - 3) * (tileW + gapX));
        float ty = (i < 3) ? topRowY : botRowY;
        D2D1_RECT_F tileRect = D2D1::RectF(tx, ty, tx + tileW, ty + tileH);
        hitRegions_.push_back({ tileRect, HitKind::AvatarOption, static_cast<uint64_t>(i) });

        bool isSelected = (state_.avatar == kind);
        bool isHovered = (hoverKind_ == HitKind::AvatarOption && hoverTaskId_ == static_cast<uint64_t>(i));

        D2D1_COLOR_F fillCol = isSelected
            ? D2D1::ColorF(0xC5D0BD, 0.98f)
            : (isHovered ? D2D1::ColorF(0xF7F4EA, 0.98f) : D2D1::ColorF(0xE4DEC9, 0.92f));
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(tileRect, 10.0f, 10.0f);
        brush_->SetColor(fillCol);
        dcTarget_->FillRoundedRectangle(rr, brush_);

        brush_->SetColor(isSelected ? D2D1::ColorF(0x211E1B) : D2D1::ColorF(isHovered ? 0x23201D : 0x787166));
        dcTarget_->DrawRoundedRectangle(rr, brush_, isSelected ? 2.1f : 1.2f);

        if (isSelected) {
            D2D1_POINT_2F badgeCenter = D2D1::Point2F(tileRect.right - 12.0f, tileRect.top + 12.0f);
            brush_->SetColor(D2D1::ColorF(0x6D9C48));
            dcTarget_->FillEllipse(D2D1::Ellipse(badgeCenter, 6.5f, 6.5f), brush_);
            brush_->SetColor(D2D1::ColorF(0xFAF8F2));
            dcTarget_->DrawLine(
                D2D1::Point2F(badgeCenter.x - 3.0f, badgeCenter.y + 0.2f),
                D2D1::Point2F(badgeCenter.x - 0.6f, badgeCenter.y + 2.6f),
                brush_, 1.6f);
            dcTarget_->DrawLine(
                D2D1::Point2F(badgeCenter.x - 0.6f, badgeCenter.y + 2.6f),
                D2D1::Point2F(badgeCenter.x + 3.4f, badgeCenter.y - 2.4f),
                brush_, 1.6f);
        }

        D2D1_RECT_F previewRect = D2D1::RectF(tileRect.left + 6.0f, tileRect.top + 10.0f, tileRect.right - 6.0f, tileRect.top + 82.0f);
        SamuraiAnim previewAnim = isHovered ? SamuraiAnim::Victory : SamuraiAnim::Idle;
        int previewFrame = isHovered ? 2 : 0;
        samurai_.DrawAvatar(dcTarget_, kind, previewRect, previewAnim, previewFrame, 0.0f, false, 0.0f, true);

        const wchar_t* label = SamuraiRenderer::GetAvatarLabel(kind);
        if (fmtSmall_ && label) {
            D2D1_RECT_F lblRect = D2D1::RectF(tileRect.left + 4.0f, tileRect.top + 90.0f, tileRect.right - 4.0f, tileRect.bottom - 6.0f);
            brush_->SetColor(D2D1::ColorF(0x211E1B));
            dcTarget_->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmtSmall_, lblRect, brush_);
        }
    }
}

void WidgetWindow::DrawSamuraiStage(float yBottom) {
    float animProg = 0.0f;
    if (animDurationMs_ > 0) {
        animProg = std::clamp(static_cast<float>(GetTickCount() - animStartMs_) / static_cast<float>(animDurationMs_), 0.0f, 1.0f);
    }

    DWORD now = GetTickCount();
    bool isWalking = !samuraiBurstActive_ && !idleBlinkActive_ && !isDragging_ && (now >= patrolPauseUntilMs_);
    SamuraiAnim drawAnim = isWalking ? SamuraiAnim::Walk : currentAnim_;
    int rawPhase = static_cast<int>(samuraiWalkPhase_) & 3;
    if (isWalking && (state_.avatar == AvatarKind::Dog || state_.avatar == AvatarKind::Rabbit)) {
        // Row 4 col 3 is a seated pose in Dog/Rabbit sheets; cycle walking strides smoothly {0,1,2,1}
        static constexpr int kWalkStride3[4] = { 0, 1, 2, 1 };
        rawPhase = kWalkStride3[rawPhase];
    }
    int drawFrame = isWalking ? rawPhase : animFrame_;
    bool facingLeft = (samuraiDir_ < 0.0f);
    float drawX = std::clamp(samuraiX_ + samuraiLungeX_, kSamuraiMinX - 8.0f, kSamuraiMaxX + 8.0f);

    D2D1_RECT_F spriteRect = D2D1::RectF(
        drawX,
        yBottom - kSamuraiSize,
        drawX + kSamuraiSize,
        yBottom);

    hitRegions_.push_back({ spriteRect, HitKind::SamuraiSprite, 0 });
    samurai_.Draw(dcTarget_, spriteRect, drawAnim, drawFrame, animProg, facingLeft, isWalking ? samuraiBobY_ : 0.0f);
    DrawCompanionParticles();

    // Floating circular "+" button raised above the bottom bar, aligned cleanly beneath "0%"
    float btnR = 20.0f;
    float btnCx = kRightColX;
    float btnCy = 382.0f;
    D2D1_RECT_F plusRect = D2D1::RectF(btnCx - btnR, btnCy - btnR, btnCx + btnR, btnCy + btnR);
    hitRegions_.push_back({ plusRect, HitKind::PlusButton, 0 });

    bool plusHover = (hoverKind_ == HitKind::PlusButton);

    const auto& theme = GetAvatarTheme(state_.avatar);
    brush_->SetColor(D2D1::ColorF(0.08f, 0.08f, 0.08f, 0.25f));
    dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(btnCx, btnCy + 2.5f), btnR + 1.0f, btnR + 1.0f), brush_);

    brush_->SetColor(D2D1::ColorF(inputFocused_ ? theme.activeBg : (plusHover ? 0xF5F1E6 : theme.plusTint), 0.97f));
    dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(btnCx, btnCy), btnR, btnR), brush_);

    brush_->SetColor(D2D1::ColorF(0x211E1B));
    dcTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(btnCx, btnCy), btnR, btnR), brush_, 2.1f);

    if (inputFocused_) {
        dcTarget_->DrawLine(D2D1::Point2F(btnCx - 6.5f, btnCy - 6.5f), D2D1::Point2F(btnCx + 6.5f, btnCy + 6.5f), brush_, 2.3f);
        dcTarget_->DrawLine(D2D1::Point2F(btnCx + 6.5f, btnCy - 6.5f), D2D1::Point2F(btnCx - 6.5f, btnCy + 6.5f), brush_, 2.3f);
    } else {
        dcTarget_->DrawLine(D2D1::Point2F(btnCx - 8.0f, btnCy), D2D1::Point2F(btnCx + 8.0f, btnCy), brush_, 2.4f);
        dcTarget_->DrawLine(D2D1::Point2F(btnCx, btnCy - 8.0f), D2D1::Point2F(btnCx, btnCy + 8.0f), brush_, 2.4f);
    }
}

void WidgetWindow::AddTaskFromInput() {
    size_t first = inputText_.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) {
        inputText_.clear();
        caretPos_ = 0;
        OpenQuickAdd(false);
        return;
    }
    size_t last = inputText_.find_last_not_of(L" \t\r\n");
    std::wstring clean = inputText_.substr(first, last - first + 1);

    if (state_.tasks.size() >= 100) {
        state_.tasks.pop_back();
    }

    TaskItem item;
    item.id = state_.nextId++;
    item.title = std::move(clean);
    item.done = false;
    item.priority = Priority::Normal;
    state_.tasks.insert(state_.tasks.begin(), std::move(item));

    inputText_.clear();
    caretPos_ = 0;
    activeScrollY_ = 0.0f;
    inputFocused_ = false;
    caretVisible_ = false;
    if (editingTaskId_ == 0) KillTimer(hwnd_, TIMER_CARET);

    SaveAppStateAtomic(state_);

    startProgress_ = displayedProgress_;
    targetProgress_ = ComputeTargetProgress();
    progressAnimStartMs_ = GetTickCount();
    progressAnimating_ = true;

    TriggerAvatarBurst(SamuraiAnim::DrawSword);
}

void WidgetWindow::ToggleTask(uint64_t id) {
    bool becameDone = false;
    bool found = false;
    for (auto& t : state_.tasks) {
        if (t.id == id) {
            t.done = !t.done;
            becameDone = t.done;
            found = true;
            break;
        }
    }
    if (!found) return;

    SaveAppStateAtomic(state_);

    startProgress_ = displayedProgress_;
    targetProgress_ = ComputeTargetProgress();
    progressAnimStartMs_ = GetTickCount();
    progressAnimating_ = true;

    if (becameDone) {
        if (targetProgress_ >= 0.999f) {
            TriggerAvatarBurst(SamuraiAnim::Victory);
        } else {
            TriggerAvatarBurst(SamuraiAnim::Slash);
        }
    } else {
        TriggerAvatarBurst(SamuraiAnim::DrawSword);
    }
}

void WidgetWindow::CycleTaskPriority(uint64_t id) {
    for (auto& t : state_.tasks) {
        if (t.id == id && !t.done) {
            int p = (static_cast<int>(t.priority) + 1) % 3;
            t.priority = static_cast<Priority>(p);
            SaveAppStateAtomic(state_);
            RenderAndPresent();
            return;
        }
    }
}

void WidgetWindow::DeleteTask(uint64_t id) {
    auto it = std::remove_if(state_.tasks.begin(), state_.tasks.end(), [id](const TaskItem& t) { return t.id == id; });
    if (it == state_.tasks.end()) return;
    state_.tasks.erase(it, state_.tasks.end());
    SaveAppStateAtomic(state_);

    startProgress_ = displayedProgress_;
    targetProgress_ = ComputeTargetProgress();
    progressAnimStartMs_ = GetTickCount();
    progressAnimating_ = true;
    UpdateTimers();
    RenderAndPresent();
}

void WidgetWindow::ClearDefeated() {
    size_t before = state_.tasks.size();
    state_.tasks.erase(
        std::remove_if(state_.tasks.begin(), state_.tasks.end(), [](const TaskItem& t) { return t.done; }),
        state_.tasks.end());
    if (state_.tasks.size() == before) return;

    SaveAppStateAtomic(state_);
    startProgress_ = displayedProgress_;
    targetProgress_ = ComputeTargetProgress();
    progressAnimStartMs_ = GetTickCount();
    progressAnimating_ = true;
    TriggerSamuraiAnim(SamuraiAnim::Slash, L"", GetAvatarBehavior(state_.avatar).clickActionMs);
}

void WidgetWindow::CommitInlineEdit() {
    if (editingTaskId_ == 0) return;
    size_t first = editText_.find_first_not_of(L" \t\r\n");
    if (first != std::wstring::npos) {
        size_t last = editText_.find_last_not_of(L" \t\r\n");
        std::wstring clean = editText_.substr(first, last - first + 1);
        for (auto& t : state_.tasks) {
            if (t.id == editingTaskId_) {
                t.title = std::move(clean);
                break;
            }
        }
        SaveAppStateAtomic(state_);
    }
    editingTaskId_ = 0;
    editText_.clear();
    if (!inputFocused_) KillTimer(hwnd_, TIMER_CARET);
    RenderAndPresent();
}

void WidgetWindow::CancelInlineEdit() {
    editingTaskId_ = 0;
    editText_.clear();
    if (!inputFocused_) KillTimer(hwnd_, TIMER_CARET);
    RenderAndPresent();
}

void WidgetWindow::SelectAvatar(AvatarKind kind) {
    avatarPickerOpen_ = false;
    state_.avatar = kind;
    samurai_.SetAvatar(kind);
    avatarSpecialMode_ = false;
    patrolLapCount_ = 0;
    samuraiBobY_ = 0.0f;
    samuraiLungeX_ = 0.0f;
    particles_.clear();
    SaveAppStateAtomic(state_);
    TriggerSamuraiAnim(SamuraiAnim::Victory, L"", 1600);
}

float WidgetWindow::ComputeTargetProgress() const {
    if (state_.tasks.empty()) return 0.0f;
    int doneCount = 0;
    for (const auto& t : state_.tasks) {
        if (t.done) ++doneCount;
    }
    return static_cast<float>(doneCount) / static_cast<float>(state_.tasks.size());
}

void WidgetWindow::TriggerAvatarBurst(SamuraiAnim anim) {
    const auto& beh = GetAvatarBehavior(state_.avatar);
    DWORD dur = beh.actionMs;
    if (anim == SamuraiAnim::DrawSword) dur = beh.focusMs;
    else if (anim == SamuraiAnim::Victory) dur = beh.victoryMs;
    TriggerSamuraiAnim(anim, L"", dur);
}

void WidgetWindow::SpawnAvatarParticles(SamuraiAnim anim) {
    if (anim != SamuraiAnim::Slash && anim != SamuraiAnim::Victory) {
        return;
    }

    float dir = (samuraiDir_ < 0.0f) ? -1.0f : 1.0f;
    float cx = samuraiX_ + kSamuraiSize * 0.5f;
    float cy = kSurfH - 42.0f;

    D2D1_COLOR_F col = D2D1::ColorF(0xE8B931);
    uint8_t shape = 2; // diamond star
    int count = 5;

    switch (state_.avatar) {
        case AvatarKind::Samurai:
            col = (anim == SamuraiAnim::Victory) ? D2D1::ColorF(0xE8B931) : D2D1::ColorF(0x6BD4E8);
            shape = 2;
            count = 4;
            break;
        case AvatarKind::Cat:
            col = D2D1::ColorF(0xFF8AA4); // pink kitty hearts
            shape = 3;
            count = 5;
            break;
        case AvatarKind::BlackCat:
            col = (anim == SamuraiAnim::Victory) ? D2D1::ColorF(0xF6CE58) : D2D1::ColorF(0xFF96B2);
            shape = (anim == SamuraiAnim::Victory) ? 2 : 3; // starry tail sparkles & pink hearts
            count = 6;
            break;
        case AvatarKind::Dog:
            col = (anim == SamuraiAnim::Victory) ? D2D1::ColorF(0xFF9E58) : D2D1::ColorF(0xF6D258);
            shape = (anim == SamuraiAnim::Victory) ? 3 : 2;
            count = 6;
            break;
        case AvatarKind::Rabbit:
            col = D2D1::ColorF(0x88CE8E); // pastel clover sparks
            shape = (anim == SamuraiAnim::Victory) ? 3 : 2;
            count = 6;
            break;
    }

    for (int i = 0; i < count; ++i) {
        float angle = -kPi * 0.85f + (static_cast<float>(i) / static_cast<float>(std::max(1, count - 1))) * (kPi * 0.7f);
        float speed = 26.0f + static_cast<float>((i * 13) % 24);
        float px = cx + dir * (12.0f + static_cast<float>(i * 4));
        float py = cy - static_cast<float>((i % 3) * 8);
        particles_.push_back({
            px, py,
            std::cosf(angle) * speed + dir * 10.0f,
            std::sinf(angle) * speed - 18.0f,
            2.6f + static_cast<float>(i % 2) * 1.1f,
            0.0f,
            0.75f + static_cast<float>(i % 3) * 0.12f,
            col,
            shape
        });
    }
}

void WidgetWindow::DrawCompanionParticles() {
    if (particles_.empty() || !brush_) return;
    for (const auto& p : particles_) {
        float t = std::clamp(p.life / std::max(0.01f, p.maxLife), 0.0f, 1.0f);
        float alpha = (1.0f - t) * p.color.a;
        D2D1_COLOR_F c = p.color;
        c.a = alpha;
        brush_->SetColor(c);

        if (p.shape == 1) {
            // Soft hollow smoke ring (Dragon idle puff)
            dcTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(p.x, p.y), p.size + t * 3.0f, p.size + t * 2.5f), brush_, 1.3f);
        } else if (p.shape == 2) {
            // 4-point sparkle cross
            float s = p.size * (1.1f - t * 0.4f);
            dcTarget_->DrawLine(D2D1::Point2F(p.x - s, p.y), D2D1::Point2F(p.x + s, p.y), brush_, 1.5f);
            dcTarget_->DrawLine(D2D1::Point2F(p.x, p.y - s), D2D1::Point2F(p.x, p.y + s), brush_, 1.5f);
        } else if (p.shape == 3) {
            // Cute mini heart
            float r = p.size * (0.95f - t * 0.25f);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x - r * 0.45f, p.y - r * 0.2f), r * 0.55f, r * 0.55f), brush_);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x + r * 0.45f, p.y - r * 0.2f), r * 0.55f, r * 0.55f), brush_);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x, p.y + r * 0.35f), r * 0.52f, r * 0.52f), brush_);
        } else {
            // Warm glowing dot / ember / petal
            float r = p.size * (1.0f - t * 0.35f);
            dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x, p.y), r, r), brush_);
        }
    }
}

void WidgetWindow::TriggerSamuraiAnim(SamuraiAnim anim, const std::wstring&, DWORD durationMs) {
    currentAnim_ = anim;
    animFrame_ = 0;
    animStartMs_ = GetTickCount();
    animDurationMs_ = durationMs;
    samuraiBurstActive_ = true;
    idleBlinkActive_ = false;
    samuraiLungeX_ = 0.0f;
    patrolPauseUntilMs_ = animStartMs_ + durationMs + 400;
    SpawnAvatarParticles(anim);
    UpdateTimers();
    RenderAndPresent();
}

void WidgetWindow::UpdateTimers() {
    if (!animTimerRunning_) {
        lastTickMs_ = GetTickCount();
        SetTimer(hwnd_, TIMER_ANIM, 45, nullptr); // ~22 FPS smooth lightweight patrol & action updates
        animTimerRunning_ = true;
    }
}

void WidgetWindow::OnAnimTick() {
    DWORD now = GetTickCount();
    float dt = std::clamp(static_cast<float>(now - lastTickMs_) / 1000.0f, 0.0f, 0.1f);
    lastTickMs_ = now;
    bool needDraw = false;

    if (!particles_.empty()) {
        for (auto& p : particles_) {
            p.life += dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            p.vy += (p.shape == 1 ? -8.0f : 28.0f) * dt;
        }
        particles_.erase(
            std::remove_if(particles_.begin(), particles_.end(), [](const CompanionParticle& p) { return p.life >= p.maxLife; }),
            particles_.end());
        needDraw = true;
    }

    if (progressAnimating_) {
        float t = static_cast<float>(now - progressAnimStartMs_) / 220.0f;
        if (t >= 1.0f) {
            displayedProgress_ = targetProgress_;
            progressAnimating_ = false;
        } else {
            displayedProgress_ = startProgress_ + (targetProgress_ - startProgress_) * EaseOutCubic(t);
        }
        needDraw = true;
    }

    const auto& beh = GetAvatarBehavior(state_.avatar);

    if (samuraiBurstActive_) {
        float t = static_cast<float>(now - animStartMs_) / static_cast<float>(std::max<DWORD>(1, animDurationMs_));
        if (t >= 1.0f) {
            samuraiBurstActive_ = false;
            currentAnim_ = SamuraiAnim::Idle;
            animFrame_ = 0;
            samuraiLungeX_ = 0.0f;
        } else if (currentAnim_ == SamuraiAnim::DrawSword) {
            // Focus / Add-Quest stance unique to each companion
            switch (state_.avatar) {
                case AvatarKind::Samurai:
                    animFrame_ = (t < 0.22f) ? std::clamp(static_cast<int>((t / 0.22f) * 3.0f), 0, 2) : 3;
                    break;
                case AvatarKind::Cat:
                case AvatarKind::BlackCat: {
                    static constexpr int kCatFocus[] = { 0, 1, 2, 1, 2, 3 };
                    animFrame_ = kCatFocus[std::clamp(static_cast<int>(t * 6.0f), 0, 5)];
                    break;
                }
                case AvatarKind::Dog: {
                    // Perked ears -> enthusiastic play-bow bounce (1 <-> 2) -> excited stance (3)
                    static constexpr int kDogFocus[] = { 0, 1, 2, 1, 2, 3 };
                    animFrame_ = kDogFocus[std::clamp(static_cast<int>(t * 6.0f), 0, 5)];
                    break;
                }
                case AvatarKind::Rabbit: {
                    // Radar ears alert -> sniff & wiggle -> alert crouch
                    static constexpr int kRabFocus[] = { 0, 1, 0, 2, 3, 3 };
                    animFrame_ = kRabFocus[std::clamp(static_cast<int>(t * 6.0f), 0, 5)];
                    break;
                }
            }
        } else if (currentAnim_ == SamuraiAnim::Slash) {
            switch (state_.avatar) {
                case AvatarKind::Samurai: {
                    static constexpr int kSlashSeq[] = { 0, 1, 2, 1, 2, 0, 1, 2, 3 };
                    animFrame_ = kSlashSeq[std::clamp(static_cast<int>(t * 9.0f), 0, 8)];
                    break;
                }
                case AvatarKind::Cat:
                case AvatarKind::BlackCat: {
                    // Playful paw-reach -> heart/star cheer -> cozy happy loaf
                    static constexpr int kCatAct[] = { 0, 1, 2, 1, 2, 3 };
                    animFrame_ = kCatAct[std::clamp(static_cast<int>(t * 6.0f), 0, 5)];
                    samuraiLungeX_ = samuraiDir_ * (state_.avatar == AvatarKind::BlackCat ? 16.0f : 12.0f) * std::sinf(t * kPi);
                    break;
                }
                case AvatarKind::Dog: {
                    // Playful "WOOF!" bark & forward zoomie scoot
                    static constexpr int kDogAct[] = { 0, 1, 2, 1, 2, 3 };
                    animFrame_ = kDogAct[std::clamp(static_cast<int>(t * 6.0f), 0, 5)];
                    samuraiLungeX_ = samuraiDir_ * 10.0f * std::sinf(t * kPi * 2.0f);
                    break;
                }
                case AvatarKind::Rabbit: {
                    // Double springy bunny boing-hop
                    static constexpr int kRabAct[] = { 0, 1, 2, 3, 0, 1, 2, 3 };
                    animFrame_ = kRabAct[std::clamp(static_cast<int>(t * 8.0f), 0, 7)];
                    break;
                }
            }
        } else if (currentAnim_ == SamuraiAnim::Victory) {
            static constexpr int kVicSamurai[] = { 0, 1, 2, 3, 2, 1, 2, 3, 2, 3 };
            static constexpr int kVicCat[]     = { 0, 1, 2, 3, 2, 1, 2, 3 };
            static constexpr int kVicDog[]     = { 0, 2, 1, 2, 3, 2, 1, 2, 3 };
            static constexpr int kVicRabbit[]  = { 0, 1, 2, 1, 2, 3, 2, 3 };
            switch (state_.avatar) {
                case AvatarKind::Samurai: animFrame_ = kVicSamurai[std::clamp(static_cast<int>(t * 10.0f), 0, 9)]; break;
                case AvatarKind::Cat:
                case AvatarKind::BlackCat: animFrame_ = kVicCat[std::clamp(static_cast<int>(t * 8.0f), 0, 7)]; break;
                case AvatarKind::Dog:     animFrame_ = kVicDog[std::clamp(static_cast<int>(t * 9.0f), 0, 8)]; break;
                case AvatarKind::Rabbit:  animFrame_ = kVicRabbit[std::clamp(static_cast<int>(t * 8.0f), 0, 7)]; break;
            }
        } else {
            animFrame_ = std::clamp(static_cast<int>(t * 4.0f), 0, 3);
        }
        needDraw = true;
    } else {
        if (idleBlinkActive_) {
            if (now - animStartMs_ >= animDurationMs_) {
                idleBlinkActive_ = false;
                currentAnim_ = SamuraiAnim::Idle;
                animFrame_ = 0;
                needDraw = true;
            }
        } else if (!isDragging_ && now < patrolPauseUntilMs_) {
            // Distinct cozy idle behaviors while resting between walks
            if (state_.avatar == AvatarKind::Dog) {
                // Dog sits, looks up curiously, or wags happily
                int dogRest = ((now / 450) % 2 == 0) ? 0 : 1;
                if (animFrame_ != dogRest) {
                    animFrame_ = dogRest;
                    needDraw = true;
                }
            } else if (state_.avatar == AvatarKind::Cat || state_.avatar == AvatarKind::BlackCat) {
                // Cat loafs cozily (frame 2) during the middle of its catnap pause
                DWORD rem = patrolPauseUntilMs_ - now;
                int catRest = (rem > 550 && rem < 2300) ? 2 : 0;
                if (animFrame_ != catRest) {
                    animFrame_ = catRest;
                    needDraw = true;
                }
            } else if (state_.avatar == AvatarKind::Rabbit) {
                // Rabbit sits upright and looks up with cute 'o' mouth
                int rabRest = ((now / 520) % 3 == 1) ? 1 : 0;
                if (animFrame_ != rabRest) {
                    animFrame_ = rabRest;
                    needDraw = true;
                }
            }
        }

        // Distinct per-avatar locomotion along the bottom taskbar edge
        if (!isDragging_ && now >= patrolPauseUntilMs_) {
            samuraiLungeX_ = 0.0f;
            float speed = beh.baseSpeed;
            float phaseRate = beh.walkPhaseRate;

            if (state_.avatar == AvatarKind::Cat || state_.avatar == AvatarKind::BlackCat) {
                if (avatarSpecialMode_) {
                    speed = beh.specialSpeed;
                    phaseRate = beh.walkPhaseRate * 1.85f;
                    samuraiBobY_ = -2.4f * std::fabs(std::sinf(samuraiWalkPhase_ * (kPi * 0.5f)));
                } else {
                    samuraiBobY_ = -1.2f * std::fabs(std::sinf(samuraiWalkPhase_ * (kPi * 0.5f)));
                }
            } else if (state_.avatar == AvatarKind::Dog) {
                // Energetic bouncy puppy trot
                samuraiBobY_ = -3.8f * std::fabs(std::sinf(samuraiWalkPhase_ * (kPi * 0.5f)));
            } else if (state_.avatar == AvatarKind::Rabbit) {
                // True discrete hop-and-land cycle
                float frac = std::fmod(samuraiWalkPhase_, 4.0f) / 4.0f;
                if (frac < 0.25f) {
                    speed = 8.0f;
                    samuraiBobY_ = 0.0f;
                } else if (frac < 0.78f) {
                    float airT = (frac - 0.25f) / 0.53f;
                    speed = 80.0f;
                    samuraiBobY_ = -11.0f * std::sinf(airT * kPi);
                } else {
                    speed = 12.0f;
                    samuraiBobY_ = 0.0f;
                }
            } else {
                samuraiBobY_ = 0.0f;
            }

            samuraiX_ += samuraiDir_ * speed * dt;
            samuraiWalkPhase_ += dt * phaseRate;

            if (samuraiX_ >= kSamuraiMaxX) {
                samuraiX_ = kSamuraiMaxX;
                samuraiDir_ = -1.0f;
                samuraiBobY_ = 0.0f;
                ++patrolLapCount_;
                avatarSpecialMode_ = (patrolLapCount_ % 2 == 1);
                patrolPauseUntilMs_ = now + beh.pauseMs;
            } else if (samuraiX_ <= kSamuraiMinX) {
                samuraiX_ = kSamuraiMinX;
                samuraiDir_ = 1.0f;
                samuraiBobY_ = 0.0f;
                ++patrolLapCount_;
                avatarSpecialMode_ = (patrolLapCount_ % 3 == 1);
                patrolPauseUntilMs_ = now + beh.pauseMs;
            }
            needDraw = true;
        }
    }

    if (needDraw) {
        RenderAndPresent();
    }
}

WidgetWindow::HitRegion WidgetWindow::HitTest(float dipX, float dipY) const {
    for (auto it = hitRegions_.rbegin(); it != hitRegions_.rend(); ++it) {
        if (PointInRect(dipX, dipY, it->rect)) {
            return *it;
        }
    }
    return {};
}

void WidgetWindow::OpenQuickAdd(bool open) {
    if (inputFocused_ == open) return;
    inputFocused_ = open;
    if (open) {
        caretPos_ = inputText_.size();
        caretVisible_ = true;
        SetTimer(hwnd_, TIMER_CARET, 530, nullptr);
    } else {
        caretVisible_ = false;
        if (editingTaskId_ == 0) KillTimer(hwnd_, TIMER_CARET);
    }
    RenderAndPresent();
}

std::wstring* WidgetWindow::ActiveTextBuffer() {
    if (editingTaskId_ != 0) return &editText_;
    if (inputFocused_) return &inputText_;
    return nullptr;
}

const std::wstring* WidgetWindow::ActiveTextBuffer() const {
    if (editingTaskId_ != 0) return &editText_;
    if (inputFocused_) return &inputText_;
    return nullptr;
}

void WidgetWindow::HandleTextChar(wchar_t ch) {
    std::wstring* buf = ActiveTextBuffer();
    if (!buf) return;

    if (ch == L'\r') {
        if (editingTaskId_ != 0) CommitInlineEdit();
        else AddTaskFromInput();
        return;
    }
    if (ch == 27) {
        if (editingTaskId_ != 0) CancelInlineEdit();
        else {
            inputText_.clear();
            caretPos_ = 0;
            OpenQuickAdd(false);
        }
        return;
    }
    if (ch == L'\b') {
        if (caretPos_ > 0 && !buf->empty()) {
            buf->erase(caretPos_ - 1, 1);
            --caretPos_;
            caretVisible_ = true;
            RenderAndPresent();
        }
        return;
    }
    if (ch >= 0x20 && buf->size() < 240) {
        buf->insert(caretPos_, 1, ch);
        ++caretPos_;
        caretVisible_ = true;
        RenderAndPresent();
    }
}

void WidgetWindow::HandleTextKeyDown(WPARAM vk) {
    std::wstring* buf = ActiveTextBuffer();
    if (!buf) return;

    if ((GetKeyState(VK_CONTROL) & 0x8000) && vk == 'V') {
        PasteFromClipboard();
        return;
    }

    switch (vk) {
        case VK_LEFT:
            if (caretPos_ > 0) --caretPos_;
            caretVisible_ = true;
            RenderAndPresent();
            break;
        case VK_RIGHT:
            if (caretPos_ < buf->size()) ++caretPos_;
            caretVisible_ = true;
            RenderAndPresent();
            break;
        case VK_HOME:
            caretPos_ = 0;
            caretVisible_ = true;
            RenderAndPresent();
            break;
        case VK_END:
            caretPos_ = buf->size();
            caretVisible_ = true;
            RenderAndPresent();
            break;
        case VK_DELETE:
            if (caretPos_ < buf->size()) {
                buf->erase(caretPos_, 1);
                caretVisible_ = true;
                RenderAndPresent();
            }
            break;
    }
}

void WidgetWindow::PasteFromClipboard() {
    std::wstring* buf = ActiveTextBuffer();
    if (!buf || !OpenClipboard(hwnd_)) return;

    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const auto* txt = static_cast<const wchar_t*>(GlobalLock(hData));
        if (txt) {
            // Bound reads by the clipboard allocation size: data is not guaranteed NUL-terminated
            const size_t maxChars = GlobalSize(hData) / sizeof(wchar_t);
            std::wstring clean;
            for (size_t i = 0; i < maxChars && txt[i] && buf->size() + clean.size() < 240; ++i) {
                wchar_t ch = txt[i];
                if (ch == L'\t') clean.push_back(L' ');
                else if (ch >= 0x20 && ch != 0x7F) clean.push_back(ch);
            }
            if (caretPos_ > buf->size()) caretPos_ = buf->size();
            buf->insert(caretPos_, clean);
            caretPos_ += clean.size();
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    caretVisible_ = true;
    RenderAndPresent();
}

void WidgetWindow::AddTrayIcon() {
    if (!trayIcon_) {
        trayIcon_ = static_cast<HICON>(LoadImageW(
            hInstance_,
            MAKEINTRESOURCEW(IDI_CHIBIDO),
            IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),
            GetSystemMetrics(SM_CYSMICON),
            LR_DEFAULTCOLOR));
    }

    nid_ = {};
    nid_.cbSize = sizeof(NOTIFYICONDATAW);
    nid_.hWnd = hwnd_;
    nid_.uID = kTrayIconId;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid_.uCallbackMessage = WM_TRAY_CALLBACK;
    nid_.hIcon = trayIcon_ ? trayIcon_ : LoadIconW(nullptr, IDI_APPLICATION);
    wcsncpy_s(nid_.szTip, L"ChibiDo - Offline Desktop Companion", _TRUNCATE);

    Shell_NotifyIconW(NIM_ADD, &nid_);
}

void WidgetWindow::RemoveTrayIcon() {
    if (nid_.hWnd) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        nid_.hWnd = nullptr;
    }
}

void WidgetWindow::ShowContextMenu(POINT screenPt) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    HMENU avatarMenu = CreatePopupMenu();
    if (avatarMenu) {
        for (size_t i = 0; i < kAvatarCount; ++i) {
            AvatarKind kind = static_cast<AvatarKind>(i);
            UINT flags = MF_STRING | (state_.avatar == kind ? MF_CHECKED : 0);
            AppendMenuW(avatarMenu, flags, CMD_AVATAR_BASE + static_cast<UINT>(i), SamuraiRenderer::GetAvatarLabel(kind));
        }
    }

    AppendMenuW(menu, MF_STRING, CMD_ADD_TASK, L"Add New Quest");
    AppendMenuW(menu, MF_STRING, CMD_CLEAR_DEFEATED, L"Clear Defeated Tasks");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CMD_OPEN_AVATAR_PICKER, L"Choose Companion Avatar...");
    if (avatarMenu) {
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(avatarMenu), L"Companion Avatar");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (state_.pinMode == PinMode::SmartBottom ? MF_CHECKED : 0), CMD_PIN_SMART, L"Pin Mode: Smart Bottom (Win+D Safe)");
    if (DesktopPinManager::IsWorkerWSupported()) {
        AppendMenuW(menu, MF_STRING | (state_.pinMode == PinMode::WorkerW ? MF_CHECKED : 0), CMD_PIN_WORKERW, L"Pin Mode: Desktop Layer (WorkerW)");
    } else {
        AppendMenuW(menu, MF_STRING | MF_GRAYED, CMD_PIN_WORKERW, L"Pin Mode: Desktop Layer (not supported on this Windows)");
    }
    AppendMenuW(menu, MF_STRING, CMD_RESET_POS, L"Reset Position");
    AppendMenuW(menu, MF_STRING | (state_.startWithWindows ? MF_CHECKED : 0), CMD_START_WIN, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CMD_EXIT, L"Exit ChibiDo");

    pinMgr_.FocusWidget();
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void WidgetWindow::ResetWindowPosition() {
    POINT pos = DesktopPinManager::GetDefaultBottomRightPosition(surfPxW_, surfPxH_);
    if (HWND parent = pinMgr_.RealParent()) {
        POINT pt = pos;
        ScreenToClient(parent, &pt);
        SetWindowPos(hwnd_, nullptr, pt.x, pt.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
        SetWindowPos(hwnd_, nullptr, pos.x, pos.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    state_.windowX = pos.x;
    state_.windowY = pos.y;
    SaveAppStateAtomic(state_);
}

} // namespace chibido
