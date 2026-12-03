#pragma once

#include "desktop_pin.hpp"
#include "samurai_renderer.hpp"
#include "types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <wincodec.h>

#include <string>
#include <vector>

namespace chibido {

class WidgetWindow {
public:
    WidgetWindow() = default;
    ~WidgetWindow();

    WidgetWindow(const WidgetWindow&) = delete;
    WidgetWindow& operator=(const WidgetWindow&) = delete;

    bool Create(HINSTANCE hInstance);
    int RunMessageLoop();

    // True when the window was destroyed without the user asking to exit,
    // e.g. Explorer recreated the desktop WorkerW parent at logon or restarted.
    bool WasDestroyedUnexpectedly() const { return destroyedUnexpectedly_; }

private:
    bool exitRequested_ = false;
    bool destroyedUnexpectedly_ = false;

    enum class HitKind {
        None,
        DragArea,
        MenuButton,
        PlusButton,
        QuickAddBox,
        TaskCheckbox,
        TaskPriority,
        TaskBody,
        TaskDelete,
        ClearDefeatedBtn,
        ToggleDefeatedBtn,
        SamuraiSprite,
        AvatarSwitchBtn,
        CloseAvatarPickerBtn,
        AvatarOption
    };

    struct HitRegion {
        D2D1_RECT_F rect{};
        HitKind kind = HitKind::None;
        uint64_t taskId = 0;
    };

    static LRESULT CALLBACK WndProcStatic(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    // Device & surface management
    bool InitFactories();
    bool RecreateSurface(UINT dpi);
    void ReleaseDeviceResources();
    void RenderAndPresent();

    // Drawing helpers (in DIP coordinates)
    void DrawVerticalBambooProgress(float cx, float yTop, float height, float progress);
    void DrawHandDrawnCard(const D2D1_RECT_F& rect, D2D1_COLOR_F fillColor);
    void DrawThemeBadge(float cx, float cy);
    void DrawActiveCard(const D2D1_RECT_F& rect);
    void DrawDefeatedCard(const D2D1_RECT_F& rect);
    void DrawAvatarPickerCard(const D2D1_RECT_F& rect);
    void DrawSamuraiStage(float yBottom);
    void DrawAvatarSwitchButton(float cx, float cy);
    void DrawCountPill(float rightX, float topY, size_t count, D2D1_COLOR_F bgColor);
    void DrawMinimizeToggle(float rightX, float topY, bool collapsed);
    void DrawMenuButton(float cx, float cy);
    void DrawOutlinedText(const wchar_t* text, UINT32 len, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect, D2D1_COLOR_F textColor);
    float MeasureTaskHeight(const std::wstring& text, float maxWidth) const;

    // State & task mutations
    void AddTaskFromInput();
    void ToggleTask(uint64_t id);
    void CycleTaskPriority(uint64_t id);
    void DeleteTask(uint64_t id);
    void ClearDefeated();
    void CommitInlineEdit();
    void CancelInlineEdit();
    void SelectAvatar(AvatarKind kind);
    float ComputeTargetProgress() const;

    // Animation & left-right patrol scheduling
    void TriggerSamuraiAnim(SamuraiAnim anim, const std::wstring& statusText, DWORD durationMs);
    void TriggerAvatarBurst(SamuraiAnim anim);
    void SpawnAvatarParticles(SamuraiAnim anim);
    void DrawCompanionParticles();
    void UpdateTimers();
    void OnAnimTick();

    // Hit testing & text input
    HitRegion HitTest(float dipX, float dipY) const;
    void OpenQuickAdd(bool open);
    void HandleTextChar(wchar_t ch);
    void HandleTextKeyDown(WPARAM vk);
    void PasteFromClipboard();
    std::wstring* ActiveTextBuffer();
    const std::wstring* ActiveTextBuffer() const;

    // Tray icon & context menu
    void AddTrayIcon();
    void RemoveTrayIcon();
    void ShowContextMenu(POINT screenPt);
    void ResetWindowPosition();

    // DPI helpers
    float DipFromPx(int px) const { return static_cast<float>(px) * 96.0f / static_cast<float>(dpi_); }
    int PxFromDip(float dip) const { return static_cast<int>(dip * static_cast<float>(dpi_) / 96.0f + 0.5f); }

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;

    // Core COM / Direct2D / DirectWrite / WIC
    ID2D1Factory* d2dFactory_ = nullptr;
    IDWriteFactory* dwriteFactory_ = nullptr;
    IWICImagingFactory* wicFactory_ = nullptr;
    ID2D1DCRenderTarget* dcTarget_ = nullptr;
    ID2D1SolidColorBrush* brush_ = nullptr; // Single cached brush reused across all draw calls

    // Cached text formats
    IDWriteTextFormat* fmtSection_ = nullptr;
    IDWriteTextFormat* fmtBody_ = nullptr;
    IDWriteTextFormat* fmtSmall_ = nullptr;
    IDWriteTextFormat* fmtPercent_ = nullptr;
    IDWriteTextFormat* fmtInput_ = nullptr;

    // Cached DIB surface for UpdateLayeredWindow
    HDC memDC_ = nullptr;
    HBITMAP dibBmp_ = nullptr;
    HGDIOBJ oldBmp_ = nullptr;
    int surfPxW_ = 0;
    int surfPxH_ = 0;

    // Subsystems
    AppState state_{};
    DesktopPinManager pinMgr_{};
    SamuraiRenderer samurai_{};
    NOTIFYICONDATAW nid_{};
    HICON trayIcon_ = nullptr;
    UINT taskbarCreatedMsg_ = 0;

    // UI interaction state
    std::vector<HitRegion> hitRegions_;
    HitKind hoverKind_ = HitKind::None;
    uint64_t hoverTaskId_ = 0;

    bool inputFocused_ = false;
    bool avatarPickerOpen_ = false;
    std::wstring inputText_;
    size_t caretPos_ = 0;
    bool caretVisible_ = false;

    uint64_t editingTaskId_ = 0;
    std::wstring editText_;

    float activeScrollY_ = 0.0f;
    float maxActiveScrollY_ = 0.0f;
    float defeatedScrollY_ = 0.0f;
    float maxDefeatedScrollY_ = 0.0f;
    D2D1_RECT_F activeCardRect_{};
    D2D1_RECT_F defeatedCardRect_{};

    bool isDragging_ = false;
    POINT dragStartScreen_{};
    POINT dragStartWin_{};

    // Animations & patrol
    float displayedProgress_ = 0.0f;
    float startProgress_ = 0.0f;
    float targetProgress_ = 0.0f;
    DWORD progressAnimStartMs_ = 0;
    bool progressAnimating_ = false;

    SamuraiAnim currentAnim_ = SamuraiAnim::Idle;
    int animFrame_ = 0;
    DWORD animStartMs_ = 0;
    DWORD animDurationMs_ = 0;
    bool samuraiBurstActive_ = false;
    bool idleBlinkActive_ = false;

    struct CompanionParticle {
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float size = 3.0f;
        float life = 0.0f;
        float maxLife = 0.8f;
        D2D1_COLOR_F color{};
        uint8_t shape = 0; // 0: spark dot, 1: smoke ring, 2: diamond star
    };

    // Left-right patrol state along bottom space
    float samuraiX_ = 16.0f;
    float samuraiDir_ = 1.0f; // +1 right, -1 left
    float samuraiWalkPhase_ = 0.0f;
    float samuraiBobY_ = 0.0f;
    float samuraiLungeX_ = 0.0f;
    bool avatarSpecialMode_ = false;
    uint32_t patrolLapCount_ = 0;
    DWORD patrolPauseUntilMs_ = 0;
    DWORD lastTickMs_ = 0;
    bool animTimerRunning_ = false;
    std::vector<CompanionParticle> particles_;
};

} // namespace chibido
