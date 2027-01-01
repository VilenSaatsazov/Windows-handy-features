#include "ui.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr DWORD kDwmDarkMode = 20, kDwmCornerPreference = 33;

}  // namespace

DWORD ReadDword(const wchar_t* key, const wchar_t* value, DWORD fallback) {
    DWORD data = 0, size = sizeof data;
    return RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, nullptr, &data, &size)
               ? fallback
               : data;
}

bool KeyDown(int key) { return GetKeyState(key) < 0; }

void Theme::Load() {
    using D2D1::ColorF;
    HIGHCONTRASTW hc = {sizeof hc, 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0);
    if (hc.dwFlags & HCF_HIGHCONTRASTON) {
        auto sys = [](int index) {
            COLORREF c = GetSysColor(index);
            return ColorF(GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f);
        };
        back = field = button = chip = sys(COLOR_WINDOW);
        text = dim = border = fieldEdge = error = sys(COLOR_WINDOWTEXT);
        accent = sys(COLOR_HIGHLIGHT);
        onAccent = sys(COLOR_HIGHLIGHTTEXT);
        dark = back.r + back.g + back.b < 1.5f;
        return;
    }
    dark = !ReadDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      L"AppsUseLightTheme", 1);
    back = ColorF(dark ? 0x202020 : 0xF3F3F3);
    field = ColorF(dark ? 0x1C1C1C : 0xFFFFFF);
    border = ColorF(dark ? 0x3A3A3A : 0xE0E0E0);
    fieldEdge = ColorF(dark ? 0x9A9A9A : 0x868686);
    text = ColorF(dark ? 0xFFFFFF : 0x1B1B1B);
    dim = ColorF(dark ? 0xC5C5C5 : 0x5D5D5D);
    accent = ColorF(dark ? 0x60CDFF : 0x005FB8);
    onAccent = ColorF(dark ? 0x000000 : 0xFFFFFF);
    error = ColorF(dark ? 0xFF99A4 : 0xC42B1C);
    button = ColorF(dark ? 0x2D2D2D : 0xFBFBFB);
    // The palette holds eight RGBA shades of the user's accent color, from light to dark.
    BYTE palette[32];
    DWORD size = sizeof palette;
    if (!RegGetValueW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                      L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette, &size) &&
        size == sizeof palette) {
        const BYTE* c = palette + (dark ? 1 : 4) * 4;
        accent = ColorF(c[0] / 255.f, c[1] / 255.f, c[2] / 255.f);
    }
    chip = accent;
    chip.a = dark ? 0.24f : 0.14f;
}

LRESULT CALLBACK Flyout::WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        Flyout* created = (Flyout*)((CREATESTRUCTW*)lp)->lpCreateParams;
        created->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)created);
    }
    Flyout* self = (Flyout*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    return self ? self->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

bool Flyout::CreateFlyout(HINSTANCE instance, const wchar_t* className, const wchar_t* title) {
    if (hwnd) return true;
    if (!d2d_) {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf())) ||
            FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       (IUnknown**)dwrite_.GetAddressOf())))
            return false;
        ComPtr<IDWriteFontCollection> fonts;
        UINT32 index = 0;
        BOOL found = FALSE;
        if (SUCCEEDED(dwrite_->GetSystemFontCollection(&fonts)))
            fonts->FindFamilyName(L"Segoe UI Variable Text", &index, &found);
        const wchar_t* family = found ? L"Segoe UI Variable Text" : L"Segoe UI";
        for (bool body : {true, false}) {
            ComPtr<IDWriteTextFormat>& format = body ? bodyFormat_ : captionFormat_;
            if (FAILED(dwrite_->CreateTextFormat(
                    family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL, body ? 14.f : 12.f, L"en-us", format.GetAddressOf())))
                return false;
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ComPtr<IDWriteInlineObject> ellipsis;
            DWRITE_TRIMMING trimming = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(format.Get(), &ellipsis)))
                format->SetTrimming(&trimming, ellipsis.Get());
        }
    }
    WNDCLASSW wc = {};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = className;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    // WS_CAPTION keeps the system shadow and rounded corners; WM_NCCALCSIZE hides the bar itself.
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wc.lpszClassName, title,
                    WS_POPUP | WS_CAPTION, 0, 0, 100, 100, nullptr, nullptr, instance, this);
    return hwnd != nullptr;
}

void Flyout::ApplyTheme() {
    theme_.Load();
    BOOL dark = theme_.dark;
    DwmSetWindowAttribute(hwnd, kDwmDarkMode, &dark, sizeof dark);
    DWORD corners = 2;
    DwmSetWindowAttribute(hwnd, kDwmCornerPreference, &corners, sizeof corners);
}

void Flyout::Place(Placement placement) {
    const bool keep = placement == Placement::Keep;
    RECT box;
    HMONITOR monitor;
    if (!keep) {
        const bool usable = anchor_ && GetWindowRect(anchor_, &box) && !IsIconic(anchor_);
        monitor = usable ? MonitorFromWindow(anchor_, MONITOR_DEFAULTTONEAREST)
                         : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info = {};
        info.cbSize = sizeof info;
        GetMonitorInfoW(monitor, &info);
        if (!usable || !IntersectRect(&box, &box, &info.rcWork)) box = info.rcWork;
        // Move to the right monitor first so that the window reports its DPI.
        SetWindowPos(hwnd, nullptr, box.left, box.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
        GetWindowRect(hwnd, &box);
        monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO info = {};
    info.cbSize = sizeof info;
    GetMonitorInfoW(monitor, &info);
    const RECT& work = info.rcWork;
    dpi_ = (float)GetDpiForWindow(hwnd);
    width_ = std::min(width_, (work.right - work.left) * 96 / dpi_ - 32);
    const int w = (int)std::lround(width_ * dpi_ / 96), h = (int)std::lround(Height() * dpi_ / 96);
    int x = box.left, y = box.top;
    if (placement == Placement::Center) {
        x += (box.right - box.left - w) / 2;
        y += (box.bottom - box.top - h) / 2;
    } else if (placement == Placement::Corner) {
        x = box.right - w - (int)std::lround(28 * dpi_ / 96);
        y = box.bottom - h - (int)std::lround(40 * dpi_ / 96);
    }
    x = std::max<int>(work.left, std::min<int>(x, work.right - w));
    y = std::max<int>(work.top, std::min<int>(y, work.bottom - h));
    SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void Flyout::Present() {
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
}

D2D1_POINT_2F Flyout::ToDips(LPARAM lp) const {
    return {GET_X_LPARAM(lp) * 96 / dpi_, GET_Y_LPARAM(lp) * 96 / dpi_};
}

D2D1_POINT_2F Flyout::CursorDips() const {
    POINT at;
    GetCursorPos(&at);
    ScreenToClient(hwnd, &at);
    return {at.x * 96 / dpi_, at.y * 96 / dpi_};
}

void Flyout::Close() {
    HWND anchor = anchor_;
    // Activate Explorer before hiding; a hidden window may not pass the focus on.
    if (GetForegroundWindow() == hwnd && anchor && IsWindow(anchor)) SetForegroundWindow(anchor);
    ShowWindow(hwnd, SW_HIDE);
    DestroyWindow(hwnd);
}

void Flyout::Fill(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c) {
    brush_->SetColor(c);
    target_->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush_.Get());
}

void Flyout::Outline(D2D1_RECT_F r, float radius, const D2D1_COLOR_F& c, float w) {
    r = {r.left + w / 2, r.top + w / 2, r.right - w / 2, r.bottom - w / 2};
    brush_->SetColor(c);
    target_->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush_.Get(), w);
}

void Flyout::Text(const std::wstring& s, IDWriteTextFormat* f, const D2D1_RECT_F& r,
                  const D2D1_COLOR_F& c, DWRITE_TEXT_ALIGNMENT align) {
    brush_->SetColor(c);
    f->SetTextAlignment(align);
    target_->DrawText(s.c_str(), (UINT32)s.size(), f, r, brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}

void Flyout::Paint() {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const D2D1_SIZE_U size = {(UINT32)rc.right, (UINT32)rc.bottom};
    if (!target_) {
        auto properties = D2D1::RenderTargetProperties();
        properties.dpiX = properties.dpiY = dpi_;
        if (FAILED(d2d_->CreateHwndRenderTarget(
                properties, D2D1::HwndRenderTargetProperties(hwnd, size), &target_)) ||
            FAILED(target_->CreateSolidColorBrush(theme_.text, &brush_))) {
            target_.Reset();
            return;
        }
    }
    const D2D1_SIZE_U current = target_->GetPixelSize();
    if (current.width != size.width || current.height != size.height) target_->Resize(size);
    target_->SetDpi(dpi_, dpi_);
    target_->BeginDraw();
    DrawAll();
    if (target_->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) {
        brush_.Reset();
        target_.Reset();
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

LRESULT Flyout::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    const HWND self = hwnd;
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wp) return 0;
            break;
        case WM_NCACTIVATE:
            // Keeps the classic frame from being painted over the client area.
            return DefWindowProcW(self, msg, wp, -1);
        case WM_NCHITTEST: {
            POINT at = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(self, &at);
            return IsControl({at.x * 96 / dpi_, at.y * 96 / dpi_}) ? HTCLIENT : HTCAPTION;
        }
        case WM_NCRBUTTONUP:
        case WM_NCLBUTTONDBLCLK:
            return 0;
        case WM_SYSCOMMAND:
            // Releasing Alt after the shortcut must not open a menu.
            if ((wp & 0xFFF0) == SC_KEYMENU) return 0;
            break;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            Paint();
            ValidateRect(self, nullptr);
            return 0;
        case WM_DPICHANGED: {
            const RECT* r = (const RECT*)lp;
            dpi_ = LOWORD(wp);
            SetWindowPos(self, nullptr, r->left, r->top, (int)std::lround(width_ * dpi_ / 96),
                         (int)std::lround(Height() * dpi_ / 96), SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(self, nullptr, FALSE);
            return 0;
        }
        case WM_CLOSE:
            Close();
            return 0;
        case WM_NCDESTROY: {
            const LRESULT result = DefWindowProcW(self, msg, wp, lp);
            SetWindowLongPtrW(self, GWLP_USERDATA, 0);
            brush_.Reset();
            target_.Reset();
            hwnd = nullptr;
            return result;
        }
    }
    return DefWindowProcW(self, msg, wp, lp);
}
