#include "samurai_renderer.hpp"
#include "resource.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace chibido {

namespace {

template <typename T>
void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

IWICBitmapSource* LoadPngFromStream(IWICImagingFactory* wic, IStream* stream) {
    if (!wic || !stream) return nullptr;

    IWICBitmapDecoder* decoder = nullptr;
    if (FAILED(wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return nullptr;
    }

    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    IWICBitmap* cachedBitmap = nullptr;

    if (SUCCEEDED(decoder->GetFrame(0, &frame))) {
        if (SUCCEEDED(wic->CreateFormatConverter(&converter))) {
            if (SUCCEEDED(converter->Initialize(
                    frame,
                    GUID_WICPixelFormat32bppPBGRA,
                    WICBitmapDitherTypeNone,
                    nullptr,
                    0.0,
                    WICBitmapPaletteTypeCustom))) {
                wic->CreateBitmapFromSource(converter, WICBitmapCacheOnLoad, &cachedBitmap);
            }
        }
    }

    SafeRelease(converter);
    SafeRelease(frame);
    SafeRelease(decoder);
    return cachedBitmap;
}

IWICBitmapSource* LoadPngFromResource(IWICImagingFactory* wic, UINT resourceId) {
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(mod, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!res) return nullptr;

    DWORD size = SizeofResource(mod, res);
    HGLOBAL loaded = LoadResource(mod, res);
    if (!loaded || size == 0) return nullptr;

    const void* data = LockResource(loaded);
    if (!data) return nullptr;

    IWICStream* wicStream = nullptr;
    if (FAILED(wic->CreateStream(&wicStream))) return nullptr;

    IWICBitmapSource* bmp = nullptr;
    if (SUCCEEDED(wicStream->InitializeFromMemory(
            const_cast<BYTE*>(reinterpret_cast<const BYTE*>(data)), size))) {
        bmp = LoadPngFromStream(wic, wicStream);
    }
    SafeRelease(wicStream);
    return bmp;
}

struct AvatarMeta {
    AvatarKind kind;
    UINT resourceId;
    const wchar_t* diskName;
    const wchar_t* label;
};

constexpr AvatarMeta kAvatarMeta[kAvatarCount] = {
    { AvatarKind::Samurai,  IDR_SAMURAI_SHEET_PNG,   L"samurai_sheet.png",   L"Samurai" },
    { AvatarKind::Cat,      IDR_CAT_SHEET_PNG,       L"cat_sheet.png",       L"Ginger Cat" },
    { AvatarKind::Dog,      IDR_DOG_SHEET_PNG,       L"dog_sheet.png",       L"Dog" },
    { AvatarKind::Rabbit,   IDR_RABBIT_SHEET_PNG,    L"rabbit_sheet.png",    L"Rabbit" },
    { AvatarKind::BlackCat, IDR_BLACK_CAT_SHEET_PNG, L"black_cat_sheet.png", L"Black Cat" },
};

size_t AvatarIndex(AvatarKind kind) {
    size_t idx = static_cast<size_t>(kind);
    return idx < kAvatarCount ? idx : 0;
}

IWICBitmapSource* LoadPngFromDiskFallback(IWICImagingFactory* wic, const wchar_t* filename) {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring dir(exePath);
    size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir.resize(slash + 1);

    std::wstring candidates[2] = {
        dir + L"assets\\" + filename,
        dir + L"..\\assets\\" + filename
    };

    for (const auto& path : candidates) {
        IWICBitmapDecoder* decoder = nullptr;
        if (SUCCEEDED(wic->CreateDecoderFromFilename(
                path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
            IWICBitmapFrameDecode* frame = nullptr;
            IWICFormatConverter* converter = nullptr;
            IWICBitmap* cached = nullptr;
            if (SUCCEEDED(decoder->GetFrame(0, &frame)) &&
                SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
                SUCCEEDED(converter->Initialize(
                    frame, GUID_WICPixelFormat32bppPBGRA,
                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                wic->CreateBitmapFromSource(converter, WICBitmapCacheOnLoad, &cached);
            }
            SafeRelease(converter);
            SafeRelease(frame);
            SafeRelease(decoder);
            if (cached) return cached;
        }
    }
    return nullptr;
}

} // namespace

SamuraiRenderer::~SamuraiRenderer() {
    ReleaseDeviceResources();
    for (auto& slot : sheets_) {
        SafeRelease(slot.wicBitmap);
    }
}

bool SamuraiRenderer::Initialize(IWICImagingFactory* wicFactory) {
    for (auto& slot : sheets_) {
        SafeRelease(slot.wicBitmap);
    }
    if (!wicFactory) return false;

    bool anyLoaded = false;
    for (size_t i = 0; i < kAvatarCount; ++i) {
        const auto& meta = kAvatarMeta[i];
        IWICBitmapSource* bmp = LoadPngFromResource(wicFactory, meta.resourceId);
        if (!bmp) {
            bmp = LoadPngFromDiskFallback(wicFactory, meta.diskName);
        }
        if (bmp) {
            sheets_[i].wicBitmap = bmp;
            bmp->GetSize(&sheets_[i].width, &sheets_[i].height);
            anyLoaded = true;
        }
    }
    return anyLoaded;
}

void SamuraiRenderer::EnsureBitmap(ID2D1RenderTarget* rt) {
    if (!rt) return;
    for (auto& slot : sheets_) {
        if (slot.wicBitmap && !slot.d2dBitmap) {
            rt->CreateBitmapFromWicBitmap(slot.wicBitmap, nullptr, &slot.d2dBitmap);
        }
    }
}

void SamuraiRenderer::ReleaseDeviceResources() {
    for (auto& slot : sheets_) {
        SafeRelease(slot.d2dBitmap);
    }
}

void SamuraiRenderer::SetAvatar(AvatarKind kind) {
    activeAvatar_ = static_cast<AvatarKind>(AvatarIndex(kind));
}

const wchar_t* SamuraiRenderer::GetAvatarLabel(AvatarKind kind) {
    return kAvatarMeta[AvatarIndex(kind)].label;
}

bool SamuraiRenderer::HasSpriteSheet() const {
    return sheets_[AvatarIndex(activeAvatar_)].wicBitmap != nullptr;
}

void SamuraiRenderer::Draw(
    ID2D1RenderTarget* rt,
    const D2D1_RECT_F& targetRect,
    SamuraiAnim anim,
    int frameIndex,
    float animProgress,
    bool facingLeft,
    float walkBobY) const {
    DrawAvatar(rt, activeAvatar_, targetRect, anim, frameIndex, animProgress, facingLeft, walkBobY, true);
}

void SamuraiRenderer::DrawAvatar(
    ID2D1RenderTarget* rt,
    AvatarKind kind,
    const D2D1_RECT_F& targetRect,
    SamuraiAnim anim,
    int frameIndex,
    float animProgress,
    bool facingLeft,
    float walkBobY,
    bool drawShadow) const {
    if (!rt) return;

    const SheetSlot& slot = sheets_[AvatarIndex(kind)];
    int row = static_cast<int>(anim);
    int col = std::clamp(frameIndex, 0, 3);

    D2D1_MATRIX_3X2_F prevTransform{};
    rt->GetTransform(&prevTransform);
    if (facingLeft) {
        float cx = (targetRect.left + targetRect.right) * 0.5f;
        float cy = (targetRect.top + targetRect.bottom) * 0.5f;
        rt->SetTransform(D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(cx, cy)) * prevTransform);
    }

    if (slot.d2dBitmap) {
        float cellW = static_cast<float>(slot.width) / 4.0f;
        float cellH = cellW;
        int numRows = std::max(1, static_cast<int>(std::round(static_cast<float>(slot.height) / cellH)));
        int clampedRow = std::clamp(row, 0, numRows - 1);
        D2D1_RECT_F srcRect = D2D1::RectF(
            col * cellW,
            clampedRow * cellH,
            (col + 1) * cellW,
            (clampedRow + 1) * cellH);

        float hopY = walkBobY;
        if (anim == SamuraiAnim::Slash) {
            switch (kind) {
                case AvatarKind::Samurai:
                    hopY += -3.0f * std::fabs(std::sinf(animProgress * 3.14159265f * 3.0f));
                    break;
                case AvatarKind::Cat:
                case AvatarKind::BlackCat:
                    hopY += -5.0f * std::fabs(std::sinf(animProgress * 3.14159265f * 2.0f));
                    break;
                case AvatarKind::Dog:
                    hopY += -7.0f * std::fabs(std::sinf(animProgress * 3.14159265f * 3.0f));
                    break;
                case AvatarKind::Rabbit:
                    hopY += -12.0f * std::fabs(std::sinf(animProgress * 3.14159265f * 2.0f));
                    break;
            }
        } else if (anim == SamuraiAnim::Victory) {
            switch (kind) {
                case AvatarKind::Samurai:
                    hopY += -4.0f * std::fabs(std::sinf(animProgress * 3.14159265f * 4.0f));
                    break;
                case AvatarKind::Cat:
                case AvatarKind::BlackCat:
                    hopY += -7.5f * std::fabs(std::sinf(animProgress * 3.14159265f * 3.0f));
                    break;
                case AvatarKind::Dog:
                    hopY += -9.0f * std::fabs(std::sinf(animProgress * 3.14159265f * 4.0f));
                    break;
                case AvatarKind::Rabbit:
                    hopY += -12.5f * std::fabs(std::sinf(animProgress * 3.14159265f * 3.0f));
                    break;
            }
        }

        D2D1_RECT_F dst = D2D1::RectF(
            targetRect.left,
            targetRect.top + hopY,
            targetRect.right,
            targetRect.bottom + hopY);

        if (drawShadow) {
            ID2D1SolidColorBrush* shadowBrush = nullptr;
            float liftScale = std::clamp(1.0f + hopY / 28.0f, 0.55f, 1.0f);
            float shadowAlpha = 0.18f * liftScale;
            if (SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.08f, 0.06f, shadowAlpha), &shadowBrush))) {
                float cx = (targetRect.left + targetRect.right) * 0.5f;
                float cy = targetRect.bottom - 2.0f;
                float rx = (targetRect.right - targetRect.left) * 0.24f * liftScale;
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, 2.8f * liftScale), shadowBrush);
                shadowBrush->Release();
            }
        }

        rt->DrawBitmap(
            slot.d2dBitmap,
            dst,
            1.0f,
            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
            srcRect);

        if (facingLeft) rt->SetTransform(prevTransform);
        return;
    }

    DrawProgrammaticFallback(rt, targetRect, anim, col, animProgress);
    if (facingLeft) rt->SetTransform(prevTransform);
}

void SamuraiRenderer::DrawProgrammaticFallback(
    ID2D1RenderTarget* rt,
    const D2D1_RECT_F& targetRect,
    SamuraiAnim anim,
    int frameIndex,
    float animProgress) const {
    float cx = (targetRect.left + targetRect.right) * 0.5f;
    float cy = (targetRect.top + targetRect.bottom) * 0.5f;
    float w = targetRect.right - targetRect.left;
    float scale = w / 96.0f;
    float bob = (anim == SamuraiAnim::Idle && frameIndex % 2 == 1) ? -1.5f * scale : 0.0f;
    if (anim == SamuraiAnim::Slash) {
        bob = -4.0f * scale * std::sinf(animProgress * 3.14159f);
    }

    ID2D1SolidColorBrush* ink = nullptr;
    ID2D1SolidColorBrush* redArmor = nullptr;
    ID2D1SolidColorBrush* gold = nullptr;
    ID2D1SolidColorBrush* skin = nullptr;
    ID2D1SolidColorBrush* blade = nullptr;

    rt->CreateSolidColorBrush(D2D1::ColorF(0x1E1B18), &ink);
    rt->CreateSolidColorBrush(D2D1::ColorF(0xB93829), &redArmor);
    rt->CreateSolidColorBrush(D2D1::ColorF(0xE8B931), &gold);
    rt->CreateSolidColorBrush(D2D1::ColorF(0xF1C29B), &skin);
    rt->CreateSolidColorBrush(D2D1::ColorF(0xDCE6EC), &blade);

    if (ink && redArmor && gold && skin && blade) {
        D2D1_ROUNDED_RECT body = D2D1::RoundedRect(
            D2D1::RectF(cx - 16 * scale, cy + 4 * scale + bob, cx + 16 * scale, cy + 32 * scale + bob),
            5 * scale, 5 * scale);
        rt->FillRoundedRectangle(body, redArmor);
        rt->DrawRoundedRectangle(body, ink, 2.0f);

        D2D1_ELLIPSE head = D2D1::Ellipse(D2D1::Point2F(cx, cy - 10 * scale + bob), 15 * scale, 13 * scale);
        rt->FillEllipse(head, skin);
        rt->DrawEllipse(head, ink, 2.0f);

        D2D1_ROUNDED_RECT dome = D2D1::RoundedRect(
            D2D1::RectF(cx - 21 * scale, cy - 28 * scale + bob, cx + 21 * scale, cy - 10 * scale + bob),
            12 * scale, 12 * scale);
        rt->FillRoundedRectangle(dome, redArmor);
        rt->DrawRoundedRectangle(dome, ink, 2.0f);

        D2D1_ELLIPSE crest = D2D1::Ellipse(D2D1::Point2F(cx, cy - 22 * scale + bob), 5 * scale, 5 * scale);
        rt->FillEllipse(crest, gold);
        rt->DrawEllipse(crest, ink, 1.5f);

        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 5 * scale, cy - 9 * scale + bob), 2 * scale, 2.5f * scale), ink);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 5 * scale, cy - 9 * scale + bob), 2 * scale, 2.5f * scale), ink);

        float angleOffset = (anim == SamuraiAnim::Slash) ? 18.0f * scale : 0.0f;
        rt->DrawLine(
            D2D1::Point2F(cx + 12 * scale, cy + 16 * scale + bob),
            D2D1::Point2F(cx + 34 * scale, cy - 6 * scale + bob + angleOffset),
            blade, 3.0f * scale);
        rt->DrawLine(
            D2D1::Point2F(cx + 12 * scale, cy + 16 * scale + bob),
            D2D1::Point2F(cx + 34 * scale, cy - 6 * scale + bob + angleOffset),
            ink, 1.0f);
    }

    SafeRelease(blade);
    SafeRelease(skin);
    SafeRelease(gold);
    SafeRelease(redArmor);
    SafeRelease(ink);
}

} // namespace chibido
