#include "canvas.h"

namespace tc {
using namespace D2D1;
namespace {
D2D1_RECT_F box(Rect r) { return RectF(r.x, r.y, r.x + r.w, r.y + r.h); }
D2D1_COLOR_F colorOf(unsigned c, float alpha) { return ColorF(c, alpha); }
}
Canvas::~Canvas() {
    icons.clear();
    brush.Reset();
    target.Reset();
    if (dc) {
        SelectObject(dc, old);
        DeleteDC(dc);
    }
    if (surface) DeleteObject(surface);
}
bool Canvas::init(float dpiScale, float panelHeight, bool white) {
    light = white;
    ink = light ? 0x121215 : 0xffffff;
    paper = light ? 0xf4f4f6 : 0x171719;
    scale = dpiScale;
    width = int(ceil((Theme::width + Theme::shadow * 2) * scale));
    height = int(ceil((panelHeight + Theme::shadow * 2) * scale));
    if (!factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())))
        return false;
    if (!font && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                            reinterpret_cast<IUnknown**>(font.GetAddressOf()))))
        return false;
    dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    surface = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!dc || !surface) return false;
    old = SelectObject(dc, surface);
    auto props = RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * scale, 96 * scale);
    RECT region{0, 0, width, height};
    if (FAILED(factory->CreateDCRenderTarget(&props, &target)) || FAILED(target->BindDC(dc, &region)) ||
        FAILED(target->CreateSolidColorBrush(ColorF(0u), &brush)))
        return false;
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    return true;
}
void Canvas::panel(float w, float h) {
    target->Clear(ColorF(0, 0.f));
    target->SetTransform(Matrix3x2F::Translation(Theme::shadow, Theme::shadow));
    for (float i = 22; i > 0; i -= 1)
        rect({-i, 5 - i, w + 2 * i, h + 2 * i}, Theme::radius + i, 0, (23 - i) * .0021f);
    rect({0, 0, w, h}, Theme::radius, 0, .75f, 1.5f);
    ramp({0, 0, w, h}, Theme::radius, light ? 0xfafafa : 0x202023, light ? 0xeeeeef : 0x141416,
         .975f - float(transparency) * .01f);
    rect({.6f, .6f, w - 1.2f, h - 1.2f}, Theme::radius - .6f, ink, .145f, 1);
}
void Canvas::begin(float h) {
    caretX = -1;
    caretArea = {};
    pendingIcons.clear();
    // The vertical gradient and soft shadow are constant between the corners.
    // Keep just the two edges and a single stretchable column in device pixels.
    int side = int(ceilf(58 * scale)), strip = 2 * side + 1;
    auto props = BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (!background && stripCache && stripCache->scale == scale && stripCache->light == light &&
        stripCache->transparency == transparency && stripCache->image.width == strip &&
        stripCache->image.height == height) {
        target->CreateBitmap(SizeU(strip, height), stripCache->image.pixels.data(), strip * 4, props,
                             &background);
    }
    if (!background && strip < width) {
        target->BeginDraw();
        panel(Theme::width - float(width - strip) / scale, h);
        if (SUCCEEDED(target->EndDraw())) {
            GdiFlush();
            target->CreateBitmap(SizeU(strip, height), pixels, width * 4, props, &background);
            // Keep at most one MiB of backdrop pixels for a quick reopen.
            if (stripCache && strip * height <= 262144) {
                auto& backdrop = stripCache->image;
                backdrop.width = strip;
                backdrop.height = height;
                size_t count = size_t(strip) * height;
                if (count > backdrop.pixels.capacity())
                    backdrop.pixels = std::vector<unsigned>(count);
                else
                    backdrop.pixels.resize(count);
                for (int y = 0; y < height; ++y)
                    std::copy_n(static_cast<unsigned*>(pixels) + y * width, strip,
                                backdrop.pixels.data() + y * strip);
                stripCache->scale = scale;
                stripCache->light = light;
                stripCache->transparency = transparency;
            }
        }
    }
    target->BeginDraw();
    if (!background) {
        panel(Theme::width, h);
        return;
    }
    target->Clear(ColorF(0, 0.f));
    target->SetTransform(Matrix3x2F::Identity());
    auto slice = [&](int from, int to, int x, int right) {
        target->DrawBitmap(
            background.Get(), RectF(float(x) / scale, 0, float(right) / scale, float(height) / scale), 1,
            D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, RectF(float(from), 0, float(to), float(height)));
    };
    slice(0, side, 0, side);
    slice(side, side + 1, side, width - side);
    slice(side + 1, strip, width - side, width);
    target->SetTransform(Matrix3x2F::Translation(Theme::shadow, Theme::shadow));
}
void Canvas::finish(HWND window, bool visible) {
    if (FAILED(target->EndDraw())) return;
    if (caretX >= 0) {
        // Save only the pixels behind the caret, including any glyph overhang.
        LONG x = LONG(std::lround((Theme::shadow + caretX) * scale));
        LONG w = std::max(1L, LONG(std::lround(1.8f * scale)));
        LONG left = std::clamp(x - w / 2, 0L, LONG(width) - w);
        caretArea = {left, LONG((Theme::shadow + 16) * scale), left + w, LONG((Theme::shadow + 40) * scale)};
        underCaret.resize(size_t(w * (caretArea.bottom - caretArea.top)));
        GdiFlush();
        auto lineStart = underCaret.data();
        for (int y = caretArea.top; y < caretArea.bottom; ++y) {
            auto row = static_cast<unsigned*>(pixels) + y * width + left;
            lineStart = std::copy_n(row, w, lineStart);
        }
        if (drawCaret) blink(window, false, true);
    }
    if (visible) present(window);
}
void Canvas::present(HWND window) {
    POINT zero{};
    SIZE size{width, height};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, nullptr, &size, dc, &zero, 0, &blend, ULW_ALPHA);
}
void Canvas::blink(HWND window, bool present, bool show) {
    if (IsRectEmpty(&caretArea)) return;
    auto saved = underCaret.data();
    const unsigned color = light ? 0xff5d5d60u : 0xffb4b4b6u;
    for (int y = caretArea.top; y < caretArea.bottom; ++y) {
        auto row = static_cast<unsigned*>(pixels) + y * width;
        for (int x = caretArea.left; x < caretArea.right; ++x, ++saved) row[x] = show ? color : *saved;
    }
    if (!present) return;
    POINT zero{};
    SIZE size{width, height};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
    UPDATELAYEREDWINDOWINFO info{};
    info.cbSize = sizeof info;
    info.hdcSrc = dc;
    info.pptSrc = &zero;
    info.psize = &size;
    info.pblend = &blend;
    info.dwFlags = ULW_ALPHA;
    info.prcDirty = &caretArea;
    if (!UpdateLayeredWindowIndirect(window, &info))
        UpdateLayeredWindow(window, nullptr, nullptr, &size, dc, &zero, 0, &blend, ULW_ALPHA);
}
bool Canvas::save(const fs::path& path) {
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(wic->CreateStream(&stream)) &&
           SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
           SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
           SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&fmt)) &&
           SUCCEEDED(frame->WritePixels(height, width * 4, width * height * 4, static_cast<BYTE*>(pixels))) &&
           SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
void Canvas::rect(Rect r, float radius, unsigned c, float alpha, float stroke) {
    brush->SetColor(colorOf(c, alpha));
    auto rr = RoundedRect(box(r), radius, radius);
    if (stroke > 0)
        target->DrawRoundedRectangle(rr, brush.Get(), stroke);
    else
        target->FillRoundedRectangle(rr, brush.Get());
}
void Canvas::ramp(Rect r, float radius, unsigned top, unsigned bottom, float alpha) {
    D2D1_GRADIENT_STOP stops[] = {{0, colorOf(top, alpha)}, {1, colorOf(bottom, alpha)}};
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> gradient;
    if (SUCCEEDED(target->CreateGradientStopCollection(stops, 2, &collection)) &&
        SUCCEEDED(target->CreateLinearGradientBrush(
            LinearGradientBrushProperties(Point2F(0, r.y), Point2F(0, r.y + r.h)), collection.Get(),
            &gradient)))
        target->FillRoundedRectangle(RoundedRect(box(r), radius, radius), gradient.Get());
}
void Canvas::line(float x, float y, float u, float v, float alpha, float thickness) {
    brush->SetColor(colorOf(ink, alpha));
    target->DrawLine(Point2F(x, y), Point2F(u, v), brush.Get(), thickness);
}
ComPtr<IDWriteTextLayout> Canvas::layout(View s, float size, float w, float h, int style, int align,
                                         bool wrap, bool path) {
    int keyId = int(size * 10) * 10 + style;
    LabelLayout* slot = nullptr;
    // Keep only small, read-only labels. Search input, emoji and paragraphs bypass the cache.
    if (!wrap && !path && w < 1000 && h <= 64 && style != 3 && style != 5 && s.size() <= 48) {
        auto hash = std::hash<View>{}(s) + size_t(keyId * 31 + int(w) * 17 + align * 11);
        slot = &labels[hash % labels.size()];
        if (slot->layout && slot->fontKey == keyId && slot->align == align && slot->w == w && slot->h == h &&
            slot->text == s)
            return slot->layout;
    }
    auto& format = formats[keyId];
    if (!format) {
        auto face = style == 2                   ? L"Segoe Fluent Icons"
                    : (style == 3 || style == 5) ? L"Segoe UI Emoji"
                    : style == 4                 ? L"Consolas"
                                                 : L"Segoe UI Variable Text";
        if (FAILED(font->CreateTextFormat(
                face, nullptr, style == 1 ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-US", &format)))
            return {};
    }
    ComPtr<IDWriteTextLayout> l;
    if (FAILED(font->CreateTextLayout(s.data(), UINT32(s.size()), format.Get(), w, h, &l))) return {};
    l->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    l->SetParagraphAlignment(wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    l->SetTextAlignment(align == 1   ? DWRITE_TEXT_ALIGNMENT_CENTER
                        : align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                     : DWRITE_TEXT_ALIGNMENT_LEADING);
    if (!wrap && style != 2 && style != 3) {
        auto& ellipsis = ellipses[keyId];
        DWRITE_TRIMMING trimOptions{DWRITE_TRIMMING_GRANULARITY_CHARACTER, path ? UINT32(L'\\') : 0u,
                                    path ? 1u : 0u};
        if (ellipsis || SUCCEEDED(font->CreateEllipsisTrimmingSign(format.Get(), &ellipsis)))
            l->SetTrimming(&trimOptions, ellipsis.Get());
    }
    if (slot) {
        slot->text = s;
        slot->fontKey = keyId;
        slot->align = align;
        slot->w = w;
        slot->h = h;
        slot->layout = l;
    }
    return l;
}
void Canvas::text(View s, Rect r, float size, float alpha, int style, int align, unsigned rgb, bool wrap,
                  bool path) {
    if (s.empty() || r.w <= 0 || alpha <= 0) return;
    auto l = layout(s, size, r.w, r.h, style, align, wrap, path);
    if (!l) return;
    brush->SetColor(colorOf(rgb ? rgb : ink, alpha));
    auto opts = D2D1_DRAW_TEXT_OPTIONS_CLIP;
    target->DrawTextLayout(Point2F(r.x, r.y), l.Get(), brush.Get(), opts);
}
void Canvas::symbol(int code, Rect r, float size, float alpha, unsigned rgb) {
    text(Str(1, wchar_t(code)), r, size, alpha, 2, 1, rgb);
}
void Canvas::icon(const Item& item, float x, float y, float alpha, bool plain) {
    if ((item.kind == Kind::App || item.kind == Kind::Switch || item.kind == Kind::RunningApp) &&
        !item.value.empty()) {
        auto it = icons.find(item.value);
        if (it == icons.end() && iconCache) {
            auto found = iconCache->find(item.value);
            if (found == iconCache->end())
                pendingIcons.try_emplace(item.value, item.shellId);
            else {
                found->second.lastUse = GetTickCount64();
                auto& b = found->second.image;
                if (!b.pixels.empty()) {
                    if (icons.size() >= 48) icons.clear();
                    it = icons.try_emplace(item.value).first;
                    auto props = BitmapProperties(
                        PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                    target->CreateBitmap(SizeU(b.width, b.height), b.pixels.data(), b.width * 4, props,
                                         &it->second);
                }
            }
        }
        if (it != icons.end() && it->second) {
            target->DrawBitmap(it->second.Get(), box({x, y, 24, 24}), alpha);
            return;
        }
        // Use the Windows app glyph while the Shell supplies the actual artwork.
        rect({x + 1, y + 1, 22, 22}, 5, ink, .08f * alpha);
        symbol(0xe71d, {x, y, 24, 24}, 14, .55f * alpha);
        return;
    }
    if (!plain) {
        Rect tile{x + 2, y + 2, 20, 20};
        ramp(tile, 5, light ? 0xffffff : 0x39393d, light ? 0xe7e7eb : 0x101014, alpha);
        rect(tile, 5, ink, .16f * alpha, .6f);
    }
    symbol(item.icon ? item.icon : 0xe756, {x, y, 24, 24}, plain ? 16.f : 13.f, alpha,
           plain       ? 0
           : item.tint ? item.tint
                       : Theme::blue);
}
void Canvas::image(const Bitmap& b, Rect r) {
    if (b.pixels.empty()) return;
    auto props = BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1Bitmap> img;
    if (FAILED(target->CreateBitmap(SizeU(b.width, b.height), b.pixels.data(), b.width * 4, props, &img)))
        return;
    float ratio = std::min(r.w / float(b.width), r.h / float(b.height));
    float w = float(b.width) * ratio, h = float(b.height) * ratio;
    target->DrawBitmap(img.Get(), box({r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h}));
}
void Canvas::measure(Paragraph& block, View s, float w, int style) {
    if (block.layout || s.empty()) return;
    auto result = layout(s, 15, w, 2000000, style, 0, true);
    DWRITE_TEXT_METRICS metrics{};
    if (result && SUCCEEDED(result->GetMetrics(&metrics))) {
        block.height = ceilf(metrics.height);
        block.layout = std::move(result);
    }
}
void Canvas::paragraph(const Paragraph& block, float x, float y) {
    if (!block.layout) return;
    brush->SetColor(colorOf(ink, .9f));
    target->DrawTextLayout(Point2F(x, y), block.layout.Get(), brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
void Canvas::scrollbar(float x, float y, float h, float extent, float offset) {
    if (extent <= h) return;
    float thumb = std::max(16.f, h * h / extent);
    float position = std::clamp(offset / (extent - h), 0.f, 1.f);
    rect({x, y + position * (h - thumb), 2.5f, thumb}, 1.25f, ink, .32f);
}
void Canvas::fade(float top, float bottom) {
    unsigned base = light ? 0xeeeeef : 0x141416;
    D2D1_GRADIENT_STOP stops[] = {
        {0, colorOf(base, 0.f)}, {.55f, colorOf(base, .44f)}, {1, colorOf(base, 1.f)}};
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> gradient;
    if (SUCCEEDED(target->CreateGradientStopCollection(stops, 3, &collection)) &&
        SUCCEEDED(target->CreateLinearGradientBrush(
            LinearGradientBrushProperties(Point2F(0, top), Point2F(0, bottom)), collection.Get(), &gradient)))
        target->FillRectangle(box({1, top, 748, bottom - top}), gradient.Get());
}
void Canvas::key(View s, float x, float y, float w) {
    rect({x, y, w, 17}, 5, ink, .045f);
    rect({x, y, w, 17}, 5, ink, .19f, 1);
    text(s, {x, y, w, 17}, 10.5f, .7f, 1, 1);
}
void Canvas::clip(Rect r) { target->PushAxisAlignedClip(box(r), D2D1_ANTIALIAS_MODE_ALIASED); }
void Canvas::pop() { target->PopAxisAlignedClip(); }
void Canvas::search(View value, float x, float w, int start, int end, bool caret) {
    searchLayout = layout(value, 20, 100000, 36, 0, 0, false);
    if (!searchLayout) return;
    DWRITE_HIT_TEST_METRICS m{};
    float a = 0, b = 0, y = 0;
    searchLayout->HitTestTextPosition(start, FALSE, &a, &y, &m);
    searchLayout->HitTestTextPosition(end, FALSE, &b, &y, &m);
    searchX = x - std::max(0.f, b - w + 3);
    clip({x - 2, 9, w + 2, 38});
    if (a != b) rect({searchX + a, 16, b - a, 25}, 2, highlight, .4f);
    brush->SetColor(colorOf(ink, .9f));
    target->DrawTextLayout(Point2F(searchX, 10), searchLayout.Get(), brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    if (a == b) {
        caretX = searchX + b;
        drawCaret = caret;
    }
    pop();
}
int Canvas::hitText(float x) {
    if (!searchLayout) return 0;
    DWRITE_HIT_TEST_METRICS m{};
    BOOL trailing = FALSE, inside = FALSE;
    searchLayout->HitTestPoint(x - searchX, 18, &trailing, &inside, &m);
    return int(m.textPosition + (trailing ? m.length : 0));
}
}
