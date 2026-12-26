#pragma once
#include "platform.h"
#include <array>
#include <d2d1_3.h>
#include <dwrite.h>
#include <wincodec.h>

namespace tc {
namespace Theme {
constexpr float width = 750, height = 475, compact = 56, shadow = 28, radius = 26;
constexpr float row = 38, inset = 8, rowRadius = 10, splitWidth = 290, bar = 36, menuWidth = 320;
constexpr float search = 20, label = 13.5f, caption = 12, key = 11;
constexpr unsigned blue = 0x499dff, red = 0xff635d, green = 0x44c889, orange = 0xffa34c;
constexpr unsigned purple = 0xc891fa, gold = 0xe4b575, teal = 0x4ed3da;
}
struct Rect {
    float x, y, w, h;
    bool contains(float a, float b) const { return a >= x && b >= y && a < x + w && b < y + h; }
};
struct GlyphCache {
    std::map<Str, Bitmap> cells;
    size_t count = 0;
    unsigned long long slowestBatch = 0;
    bool light = false;
};
struct Paragraph {
    ComPtr<IDWriteTextLayout> layout;
    float height = 0;
};
struct ShellIcon {
    Bitmap image;
    ULONGLONG lastUse = 0;
};
using ShellIcons = std::map<Str, ShellIcon>;
using IconRequests = std::map<Str, Bytes>;
struct PanelStrip {
    Bitmap image;
    float scale = 0;
    int transparency = 0;
    bool light = false;
};
struct LabelLayout {
    Str text;
    int fontKey = 0, align = 0;
    float w = 0, h = 0;
    ComPtr<IDWriteTextLayout> layout;
};
struct Canvas {
    PanelStrip* stripCache = nullptr;
    std::array<LabelLayout, 64> labels;
    HDC dc = nullptr;
    HBITMAP surface = nullptr;
    HGDIOBJ old = nullptr;
    void* pixels = nullptr;
    int width = 0, height = 0;
    float scale = 1;
    bool light = false;
    int transparency = 0;
    unsigned highlight = Theme::blue;
    BYTE opacity = 255;
    void present(HWND window);
    unsigned ink = 0xffffff, paper = 0x161618;
    ComPtr<ID2D1Bitmap> background;
    float caretX = -1;
    bool drawCaret = false;
    RECT caretArea{};
    std::vector<unsigned> underCaret;
    ShellIcons* iconCache = nullptr;
    IconRequests pendingIcons;
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> font;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    std::map<Str, ComPtr<ID2D1Bitmap>> icons;
    std::map<int, ComPtr<IDWriteTextFormat>> formats;
    std::map<int, ComPtr<IDWriteInlineObject>> ellipses;
    ComPtr<IDWriteTextLayout> searchLayout;
    float searchX = 50;

    ~Canvas();
    bool init(float dpiScale, float panelHeight, bool white);
    void begin(float panelHeight);
    void rasterize(GlyphCache& cache, const Strings& glyphs);
    void finish(HWND window, bool visible);
    void panel(float w, float h);
    void blink(HWND window, bool present, bool show);
    bool save(const fs::path& file);
    void rect(Rect r, float radius, unsigned color, float alpha = 1, float stroke = 0);
    void ramp(Rect r, float radius, unsigned top, unsigned bottom, float alpha = 1);
    void line(float x, float y, float u, float v, float alpha, float thickness = 1);
    ComPtr<IDWriteTextLayout> layout(View s, float size, float w, float h, int style, int align, bool wrap,
                                     bool path = false);
    void text(View s, Rect r, float size = Theme::label, float alpha = .88f, int style = 1, int align = 0,
              unsigned rgb = 0, bool wrap = false, bool path = false);
    void symbol(int code, Rect r, float size, float alpha = .9f, unsigned rgb = 0);
    void icon(const Item& item, float x, float y, float alpha, bool plain);
    void image(const Bitmap& bitmap, Rect frame);
    void fade(float top, float bottom);
    void measure(Paragraph& block, View s, float w, int style = 0);
    void paragraph(const Paragraph& block, float x, float y);
    void scrollbar(float x, float y, float h, float extent, float offset);
    void key(View s, float x, float y, float w = 18);
    void clip(Rect r);
    void pop();
    void search(View value, float x, float w, int start, int end, bool caret);
    int hitText(float x);
};
}
