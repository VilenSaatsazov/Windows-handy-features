// Shared base of the program's borderless windows: theme, drawing and placement.
#pragma once
#include <windows.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <string>

DWORD ReadDword(const wchar_t* key, const wchar_t* value, DWORD fallback);
bool KeyDown(int key);

struct Theme {
    bool dark = false;
    D2D1_COLOR_F back, field, border, fieldEdge, text, dim, accent, onAccent, error, button, chip;
    void Load();
};

enum class Placement { Keep, Center, Corner };

class Flyout {
public:
    HWND hwnd = nullptr;
    virtual ~Flyout() = default;

protected:
    template <class T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    HWND anchor_ = nullptr;  // The Explorer window; may be null.
    Theme theme_;
    float dpi_ = 96, width_ = 0;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<IDWriteTextFormat> bodyFormat_, captionFormat_;
    ComPtr<ID2D1HwndRenderTarget> target_;
    ComPtr<ID2D1SolidColorBrush> brush_;

    virtual float Height() const = 0;
    // The window can be dragged by every point that is not a control.
    virtual bool IsControl(D2D1_POINT_2F p) const = 0;
    virtual void DrawAll() = 0;
    virtual LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);

    bool CreateFlyout(HINSTANCE instance, const wchar_t* className, const wchar_t* title);
    void ApplyTheme();
    void Place(Placement placement);
    void Present();
    void Close();

    D2D1_POINT_2F ToDips(LPARAM lp) const;
    D2D1_POINT_2F CursorDips() const;
    static bool Inside(const D2D1_RECT_F& r, D2D1_POINT_2F p) {
        return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
    }
    void Fill(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& c);
    void Outline(D2D1_RECT_F r, float radius, const D2D1_COLOR_F& c, float w = 1);
    void Text(const std::wstring& s, IDWriteTextFormat* f, const D2D1_RECT_F& r,
              const D2D1_COLOR_F& c, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);

private:
    ComPtr<ID2D1Factory> d2d_;

    void Paint();
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
};
