#pragma once

#include "animation_loader.h"
#include "win_raii.h"

#include <windows.h>
#include <cstdint>
#include <functional>

namespace dc {

class OverlayWindow {
public:
    OverlayWindow() = default;
    ~OverlayWindow();

    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    bool create(HINSTANCE hInstance, int initialSizePx);
    void destroy();

    void setVisible(bool visible);
    bool isVisible() const noexcept { return visible_; }

    // Queries monitor DPI at (centerX, centerY) and returns physical pixel size for logicalDipSize.
    int computePhysicalSizeForPoint(int centerX, int centerY, int logicalDipSize) const;

    // Updates sprite pixels and/or screen position via UpdateLayeredWindow.
    // Skips work completely when neither frame content nor integer coordinates changed.
    void present(const ResolvedFrame& frame,
                 int centerX,
                 int centerY,
                 int physicalSizePx,
                 uint64_t frameIdentityHash,
                 bool forceRedraw = false);

    // Releases the reusable DIBSection when hidden to minimize memory & GDI footprint.
    void releaseSurface();

    // Ensures HWND_TOPMOST ordering without activating or stealing focus.
    void ensureTopmost();

    HWND hwnd() const noexcept { return hwnd_; }
    int currentPhysicalSize() const noexcept { return dibSize_; }

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    bool ensureSurfaceSize(int sizePx);
    void rasterizePremultipliedFrame(const ResolvedFrame& frame);

    HWND hwnd_ = nullptr;
    HINSTANCE hInstance_ = nullptr;
    bool visible_ = false;

    // Reusable 32bpp top-down DIBSection (only 1 GDI bitmap + 1 mem DC for the entire app)
    UniqueDC memDC_;
    UniqueGdiObj<HBITMAP> dibBitmap_;
    HGDIOBJ oldBitmap_ = nullptr;
    uint32_t* dibBits_ = nullptr;
    int dibSize_ = 0;

    // Dirty tracking so idle static frames perform 0 UpdateLayeredWindow calls
    uint64_t lastFrameHash_ = 0;
    int lastTopLeftX_ = -999999;
    int lastTopLeftY_ = -999999;
    int lastPresentedSize_ = 0;
};

} // namespace dc
