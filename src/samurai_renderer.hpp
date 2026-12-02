#pragma once

#include "types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d2d1.h>
#include <wincodec.h>

namespace chibido {

// Manages the 4x5 chibi companion sprite sheets (embedded PNG resources or disk fallback)
// for Samurai, Cat, Dog, Rabbit, and Dragon plus procedural Direct2D fallback.
class SamuraiRenderer {
public:
    SamuraiRenderer() = default;
    ~SamuraiRenderer();

    SamuraiRenderer(const SamuraiRenderer&) = delete;
    SamuraiRenderer& operator=(const SamuraiRenderer&) = delete;

    bool Initialize(IWICImagingFactory* wicFactory);
    void EnsureBitmap(ID2D1RenderTarget* rt);
    void ReleaseDeviceResources();

    void SetAvatar(AvatarKind kind);
    AvatarKind GetAvatar() const { return activeAvatar_; }

    static const wchar_t* GetAvatarLabel(AvatarKind kind);

    void Draw(
        ID2D1RenderTarget* rt,
        const D2D1_RECT_F& targetRect,
        SamuraiAnim anim,
        int frameIndex,
        float animProgress,
        bool facingLeft = false,
        float walkBobY = 0.0f) const;

    void DrawAvatar(
        ID2D1RenderTarget* rt,
        AvatarKind kind,
        const D2D1_RECT_F& targetRect,
        SamuraiAnim anim,
        int frameIndex,
        float animProgress,
        bool facingLeft = false,
        float walkBobY = 0.0f,
        bool drawShadow = true) const;

    bool HasSpriteSheet() const;

private:
    struct SheetSlot {
        IWICBitmapSource* wicBitmap = nullptr;
        ID2D1Bitmap* d2dBitmap = nullptr;
        UINT width = 512;
        UINT height = 640;
    };

    void DrawProgrammaticFallback(
        ID2D1RenderTarget* rt,
        const D2D1_RECT_F& targetRect,
        SamuraiAnim anim,
        int frameIndex,
        float animProgress) const;

    SheetSlot sheets_[kAvatarCount]{};
    AvatarKind activeAvatar_ = AvatarKind::Samurai;
};

} // namespace chibido
