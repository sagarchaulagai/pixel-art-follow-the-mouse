#pragma once

#include <windows.h>
#include <objbase.h>
#include <utility>

namespace dc {

class UniqueHandle {
public:
    UniqueHandle() = default;
    explicit UniqueHandle(HANDLE h) noexcept : handle_(h) {}
    ~UniqueHandle() { reset(); }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    void reset(HANDLE h = nullptr) noexcept {
        if (handle_ && handle_ != INVALID_HANDLE_VALUE) {
            ::CloseHandle(handle_);
        }
        handle_ = h;
    }

    HANDLE get() const noexcept { return handle_; }
    explicit operator bool() const noexcept { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }

private:
    HANDLE handle_ = nullptr;
};

template <typename T>
class UniqueGdiObj {
public:
    UniqueGdiObj() = default;
    explicit UniqueGdiObj(T obj) noexcept : obj_(obj) {}
    ~UniqueGdiObj() { reset(); }

    UniqueGdiObj(const UniqueGdiObj&) = delete;
    UniqueGdiObj& operator=(const UniqueGdiObj&) = delete;

    UniqueGdiObj(UniqueGdiObj&& other) noexcept : obj_(std::exchange(other.obj_, nullptr)) {}
    UniqueGdiObj& operator=(UniqueGdiObj&& other) noexcept {
        if (this != &other) {
            reset();
            obj_ = std::exchange(other.obj_, nullptr);
        }
        return *this;
    }

    void reset(T obj = nullptr) noexcept {
        if (obj_) {
            ::DeleteObject(obj_);
        }
        obj_ = obj;
    }

    T get() const noexcept { return obj_; }
    explicit operator bool() const noexcept { return obj_ != nullptr; }

private:
    T obj_ = nullptr;
};

class UniqueDC {
public:
    UniqueDC() = default;
    explicit UniqueDC(HDC hdc) noexcept : hdc_(hdc) {}
    ~UniqueDC() { reset(); }

    UniqueDC(const UniqueDC&) = delete;
    UniqueDC& operator=(const UniqueDC&) = delete;

    UniqueDC(UniqueDC&& other) noexcept : hdc_(std::exchange(other.hdc_, nullptr)) {}
    UniqueDC& operator=(UniqueDC&& other) noexcept {
        if (this != &other) {
            reset();
            hdc_ = std::exchange(other.hdc_, nullptr);
        }
        return *this;
    }

    void reset(HDC hdc = nullptr) noexcept {
        if (hdc_) {
            ::DeleteDC(hdc_);
        }
        hdc_ = hdc;
    }

    HDC get() const noexcept { return hdc_; }
    explicit operator bool() const noexcept { return hdc_ != nullptr; }

private:
    HDC hdc_ = nullptr;
};

class UniqueScreenDC {
public:
    explicit UniqueScreenDC(HWND hwnd = nullptr) noexcept : hwnd_(hwnd), hdc_(::GetDC(hwnd)) {}
    ~UniqueScreenDC() {
        if (hdc_) {
            ::ReleaseDC(hwnd_, hdc_);
        }
    }

    UniqueScreenDC(const UniqueScreenDC&) = delete;
    UniqueScreenDC& operator=(const UniqueScreenDC&) = delete;

    HDC get() const noexcept { return hdc_; }
    explicit operator bool() const noexcept { return hdc_ != nullptr; }

private:
    HWND hwnd_ = nullptr;
    HDC hdc_ = nullptr;
};

class UniqueHIcon {
public:
    UniqueHIcon() = default;
    explicit UniqueHIcon(HICON icon) noexcept : icon_(icon) {}
    ~UniqueHIcon() { reset(); }

    UniqueHIcon(const UniqueHIcon&) = delete;
    UniqueHIcon& operator=(const UniqueHIcon&) = delete;

    UniqueHIcon(UniqueHIcon&& other) noexcept : icon_(std::exchange(other.icon_, nullptr)) {}
    UniqueHIcon& operator=(UniqueHIcon&& other) noexcept {
        if (this != &other) {
            reset();
            icon_ = std::exchange(other.icon_, nullptr);
        }
        return *this;
    }

    void reset(HICON icon = nullptr) noexcept {
        if (icon_) {
            ::DestroyIcon(icon_);
        }
        icon_ = icon;
    }

    HICON get() const noexcept { return icon_; }
    explicit operator bool() const noexcept { return icon_ != nullptr; }

private:
    HICON icon_ = nullptr;
};

class UniqueHMenu {
public:
    UniqueHMenu() = default;
    explicit UniqueHMenu(HMENU menu) noexcept : menu_(menu) {}
    ~UniqueHMenu() { reset(); }

    UniqueHMenu(const UniqueHMenu&) = delete;
    UniqueHMenu& operator=(const UniqueHMenu&) = delete;

    UniqueHMenu(UniqueHMenu&& other) noexcept : menu_(std::exchange(other.menu_, nullptr)) {}
    UniqueHMenu& operator=(UniqueHMenu&& other) noexcept {
        if (this != &other) {
            reset();
            menu_ = std::exchange(other.menu_, nullptr);
        }
        return *this;
    }

    void reset(HMENU menu = nullptr) noexcept {
        if (menu_) {
            ::DestroyMenu(menu_);
        }
        menu_ = menu;
    }

    HMENU release() noexcept { return std::exchange(menu_, nullptr); }
    HMENU get() const noexcept { return menu_; }
    explicit operator bool() const noexcept { return menu_ != nullptr; }

private:
    HMENU menu_ = nullptr;
};

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : ptr_(std::exchange(other.ptr_, nullptr)) {}
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            reset();
            ptr_ = std::exchange(other.ptr_, nullptr);
        }
        return *this;
    }

    void reset() noexcept {
        if (ptr_) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

    T** put() noexcept {
        reset();
        return &ptr_;
    }

    T* get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
};

class ComScope {
public:
    ComScope() noexcept {
        hr_ = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    }
    ~ComScope() {
        if (SUCCEEDED(hr_)) {
            ::CoUninitialize();
        }
    }

    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

    bool ok() const noexcept { return SUCCEEDED(hr_) || hr_ == RPC_E_CHANGED_MODE; }

private:
    HRESULT hr_ = E_FAIL;
};

} // namespace dc
