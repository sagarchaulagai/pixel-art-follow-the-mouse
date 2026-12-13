#include "overlay_window.h"

#include <shellscalingapi.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace dc {

namespace {

constexpr wchar_t kOverlayClassName[] = L"DesktopCompanion_OverlayWnd_v1";

inline uint8_t clampByte(int v) noexcept {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

} // namespace

OverlayWindow::~OverlayWindow() {
    destroy();
}

LRESULT CALLBACK OverlayWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_ERASEBKGND:
            return 1;
        case WM_SETCURSOR:
            return TRUE;
        default:
            return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

bool OverlayWindow::create(HINSTANCE hInstance, int initialSizePx) {
    hInstance_ = hInstance;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = 0;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance_;
    wc.lpszClassName = kOverlayClassName;
    ::RegisterClassExW(&wc);

    DWORD exStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
                    WS_EX_NOACTIVATE | WS_EX_TOPMOST;
    DWORD style = WS_POPUP;

    int sz = std::clamp(initialSizePx, 32, 320);
    hwnd_ = ::CreateWindowExW(
        exStyle,
        kOverlayClassName,
        L"",
        style,
        0, 0, sz, sz,
        nullptr,
        nullptr,
        hInstance_,
        nullptr
    );

    return hwnd_ != nullptr;
}

void OverlayWindow::destroy() {
    releaseSurface();
    if (hwnd_) {
        ::DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    visible_ = false;
}

void OverlayWindow::releaseSurface() {
    if (memDC_ && oldBitmap_) {
        ::SelectObject(memDC_.get(), oldBitmap_);
        oldBitmap_ = nullptr;
    }
    dibBitmap_.reset();
    memDC_.reset();
    dibBits_ = nullptr;
    dibSize_ = 0;
    lastFrameHash_ = 0;
    lastPresentedSize_ = 0;
}

bool OverlayWindow::ensureSurfaceSize(int sizePx) {
    sizePx = std::clamp(sizePx, 32, 320);
    if (dibBits_ && dibSize_ == sizePx && memDC_ && dibBitmap_) {
        return true;
    }

    releaseSurface();

    UniqueScreenDC screenDC(nullptr);
    if (!screenDC) return false;

    HDC rawMemDC = ::CreateCompatibleDC(screenDC.get());
    if (!rawMemDC) return false;
    memDC_.reset(rawMemDC);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = sizePx;
    bmi.bmiHeader.biHeight = -sizePx; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP rawBmp = ::CreateDIBSection(screenDC.get(), &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!rawBmp || !bits) {
        releaseSurface();
        return false;
    }

    dibBitmap_.reset(rawBmp);
    oldBitmap_ = ::SelectObject(memDC_.get(), dibBitmap_.get());
    dibBits_ = static_cast<uint32_t*>(bits);
    dibSize_ = sizePx;
    return true;
}

void OverlayWindow::setVisible(bool visible) {
    if (!hwnd_) return;
    visible_ = visible;
    if (visible) {
        ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        ensureTopmost();
        lastFrameHash_ = 0; // Force next present
    } else {
        ::ShowWindow(hwnd_, SW_HIDE);
        releaseSurface();
    }
}

void OverlayWindow::ensureTopmost() {
    if (!hwnd_ || !visible_) return;
    ::SetWindowPos(
        hwnd_,
        HWND_TOPMOST,
        0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER
    );
}

int OverlayWindow::computePhysicalSizeForPoint(int centerX, int centerY, int logicalDipSize) const {
    UINT dpi = 96;
    POINT pt{centerX, centerY};
    HMONITOR hmon = ::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        UINT dpiX = 96, dpiY = 96;
        if (SUCCEEDED(::GetDpiForMonitor(hmon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX >= 72) {
            dpi = dpiX;
        }
    }
    int px = static_cast<int>(std::lround(logicalDipSize * (static_cast<double>(dpi) / 96.0)));
    return std::clamp(px, 32, 320);
}

void OverlayWindow::rasterizePremultipliedFrame(const ResolvedFrame& frame) {
    if (!dibBits_ || dibSize_ <= 0) return;

    const int dstSize = dibSize_;
    std::memset(dibBits_, 0, static_cast<size_t>(dstSize) * static_cast<size_t>(dstSize) * 4u);

    if (!frame.bitmap || !frame.bitmap->valid()) return;

    const auto& src = *frame.bitmap;
    const FrameSpec& r = frame.rect;
    const int canon = std::max(1, frame.canonicalSize);
    const double scale = static_cast<double>(dstSize) / static_cast<double>(canon);
    const double invScale = static_cast<double>(canon) / static_cast<double>(dstSize);

    // Map trimmed tile's canonical destination bounds into [0, dstSize)
    int dx0 = std::clamp(static_cast<int>(std::floor(r.offsetX * scale)), 0, dstSize);
    int dy0 = std::clamp(static_cast<int>(std::floor(r.offsetY * scale)), 0, dstSize);
    int dx1 = std::clamp(static_cast<int>(std::ceil((r.offsetX + r.w) * scale)), 0, dstSize);
    int dy1 = std::clamp(static_cast<int>(std::ceil((r.offsetY + r.h) * scale)), 0, dstSize);

    const uint8_t* srcData = src.pixels.data();
    const int srcStride = src.width * 4;
    const int minSX = r.x;
    const int minSY = r.y;
    const int maxSX = r.x + r.w - 1;
    const int maxSY = r.y + r.h - 1;

    // Helper: premultiplied BGRA bilinear sample clamped strictly within frame rect
    auto sampleBilinear = [&](double fx, double fy, float& outB, float& outG, float& outR, float& outA) {
        if (fx < minSX - 0.5 || fx > maxSX + 0.5 || fy < minSY - 0.5 || fy > maxSY + 0.5) {
            outB = outG = outR = outA = 0.0f;
            return;
        }
        double cx = std::clamp(fx, static_cast<double>(minSX), static_cast<double>(maxSX));
        double cy = std::clamp(fy, static_cast<double>(minSY), static_cast<double>(maxSY));
        int x0 = static_cast<int>(std::floor(cx));
        int y0 = static_cast<int>(std::floor(cy));
        int x1 = std::min(x0 + 1, maxSX);
        int y1 = std::min(y0 + 1, maxSY);
        float tx = static_cast<float>(cx - x0);
        float ty = static_cast<float>(cy - y0);

        const uint8_t* p00 = srcData + y0 * srcStride + x0 * 4;
        const uint8_t* p10 = srcData + y0 * srcStride + x1 * 4;
        const uint8_t* p01 = srcData + y1 * srcStride + x0 * 4;
        const uint8_t* p11 = srcData + y1 * srcStride + x1 * 4;

        float w00 = (1.0f - tx) * (1.0f - ty);
        float w10 = tx * (1.0f - ty);
        float w01 = (1.0f - tx) * ty;
        float w11 = tx * ty;

        outB = p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11;
        outG = p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11;
        outR = p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11;
        outA = p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11;
    };

    // Use 2x2 supersampling when downscaling meaningfully (e.g. 128 -> 64/80/96) for crisp anti-aliased detail
    const bool supersample = (invScale > 1.15);
    const double subOff = 0.25 * invScale;

    for (int dy = dy0; dy < dy1; ++dy) {
        double canonY = (dy + 0.5) * invScale;
        double srcY = (canonY - r.offsetY) + r.y - 0.5;
        uint8_t* dstRow = reinterpret_cast<uint8_t*>(dibBits_ + dy * dstSize);

        for (int dx = dx0; dx < dx1; ++dx) {
            double canonX = (dx + 0.5) * invScale;
            double srcX = (canonX - r.offsetX) + r.x - 0.5;

            float b = 0, g = 0, rv = 0, a = 0;
            if (supersample) {
                float b0, g0, r0, a0, b1, g1, r1, a1, b2, g2, r2, a2, b3, g3, r3, a3;
                sampleBilinear(srcX - subOff, srcY - subOff, b0, g0, r0, a0);
                sampleBilinear(srcX + subOff, srcY - subOff, b1, g1, r1, a1);
                sampleBilinear(srcX - subOff, srcY + subOff, b2, g2, r2, a2);
                sampleBilinear(srcX + subOff, srcY + subOff, b3, g3, r3, a3);
                b  = 0.25f * (b0 + b1 + b2 + b3);
                g  = 0.25f * (g0 + g1 + g2 + g3);
                rv = 0.25f * (r0 + r1 + r2 + r3);
                a  = 0.25f * (a0 + a1 + a2 + a3);
            } else {
                sampleBilinear(srcX, srcY, b, g, rv, a);
            }

            uint8_t ia = clampByte(static_cast<int>(a + 0.5f));
            // Enforce strict premultiplied invariant (B,G,R <= A) required by UpdateLayeredWindow
            uint8_t ib = std::min(ia, clampByte(static_cast<int>(b + 0.5f)));
            uint8_t ig = std::min(ia, clampByte(static_cast<int>(g + 0.5f)));
            uint8_t ir = std::min(ia, clampByte(static_cast<int>(rv + 0.5f)));

            uint8_t* p = dstRow + dx * 4;
            p[0] = ib;
            p[1] = ig;
            p[2] = ir;
            p[3] = ia;
        }
    }
}

void OverlayWindow::present(const ResolvedFrame& frame,
                            int centerX,
                            int centerY,
                            int physicalSizePx,
                            uint64_t frameIdentityHash,
                            bool forceRedraw) {
    if (!hwnd_ || !visible_) return;

    int sizePx = std::clamp(physicalSizePx, 32, 320);
    int topLeftX = centerX - sizePx / 2;
    int topLeftY = centerY - sizePx / 2;

    bool sizeChanged = (sizePx != lastPresentedSize_) || !dibBits_;
    bool frameChanged = (frameIdentityHash != lastFrameHash_) || sizeChanged || forceRedraw;
    bool posChanged = (topLeftX != lastTopLeftX_) || (topLeftY != lastTopLeftY_);

    if (!frameChanged && !posChanged) {
        return; // Zero-cost no-op while stationary on a static frame
    }

    if (!ensureSurfaceSize(sizePx)) return;

    if (frameChanged) {
        rasterizePremultipliedFrame(frame);
        lastFrameHash_ = frameIdentityHash;
    }

    POINT ptDst{topLeftX, topLeftY};
    POINT ptSrc{0, 0};
    SIZE wndSize{sizePx, sizePx};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.BlendFlags = 0;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    UniqueScreenDC screenDC(nullptr);
    if (screenDC) {
        ::UpdateLayeredWindow(
            hwnd_,
            screenDC.get(),
            &ptDst,
            &wndSize,
            memDC_.get(),
            &ptSrc,
            0,
            &blend,
            ULW_ALPHA
        );
    }

    lastTopLeftX_ = topLeftX;
    lastTopLeftY_ = topLeftY;
    lastPresentedSize_ = sizePx;
}

} // namespace dc
