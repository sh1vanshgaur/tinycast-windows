#include "core.h"
#include <dwrite_2.h>

namespace tc {
namespace {
// Use the font's vector color layers without retaining a gradient graph for each glyph.
class ColorRenderer final : public IDWriteTextRenderer {
    LONG references = 1;
    Canvas& canvas;
    ComPtr<IDWriteFactory2> font;

  public:
    explicit ColorRenderer(Canvas& surface) : canvas(surface) { canvas.font.As(&font); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(IDWritePixelSnapping) &&
            id != __uuidof(IDWriteTextRenderer))
            return E_NOINTERFACE;
        *object = static_cast<IDWriteTextRenderer*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references); }
    ULONG STDMETHODCALLTYPE Release() override {
        auto left = InterlockedDecrement(&references);
        if (!left) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* value) override {
        *value = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) override {
        *m = {1, 0, 0, 1, 0, 0};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* scale) override {
        *scale = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*,
                                            IUnknown*) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*,
                                                IUnknown*) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL,
                                               IUnknown*) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE mode,
                                           const DWRITE_GLYPH_RUN* run,
                                           const DWRITE_GLYPH_RUN_DESCRIPTION* desc, IUnknown*) override {
        ComPtr<IDWriteColorGlyphRunEnumerator> colors;
        if (!font || FAILED(font->TranslateColorGlyphRun(x, y, run, desc, mode, nullptr, 0, &colors))) {
            canvas.brush->SetColor(D2D1::ColorF(canvas.ink));
            canvas.target->DrawGlyphRun({x, y}, run, canvas.brush.Get(), mode);
            return S_OK;
        }
        BOOL more = FALSE;
        while (SUCCEEDED(colors->MoveNext(&more)) && more) {
            const DWRITE_COLOR_GLYPH_RUN* layer = nullptr;
            if (FAILED(colors->GetCurrentRun(&layer))) return E_FAIL;
            if (layer->paletteIndex == 0xffff)
                canvas.brush->SetColor(D2D1::ColorF(canvas.ink));
            else
                canvas.brush->SetColor(layer->runColor);
            canvas.target->DrawGlyphRun({layer->baselineOriginX, layer->baselineOriginY}, &layer->glyphRun,
                                        canvas.brush.Get(), mode);
        }
        return S_OK;
    }
};
}

void Canvas::rasterize(GlyphCache& cache, const Strings& glyphs) {
    constexpr int side = 64;
    Strings missing;
    for (auto& glyph : glyphs)
        if (!cache.cells.count(glyph)) missing.push_back(glyph);
    if (missing.empty()) return;
    auto startTime = GetTickCount64();
    if (cache.cells.size() + missing.size() > 160) {
        for (auto i = cache.cells.begin(); i != cache.cells.end();) {
            if (std::find(glyphs.begin(), glyphs.end(), i->first) == glyphs.end())
                i = cache.cells.erase(i);
            else
                ++i;
        }
    }
    ComPtr<IDWriteTextRenderer> renderer;
    renderer.Attach(new ColorRenderer(*this));
    int columns = width / side;
    int batch = columns * (height / side);
    for (int start = 0; batch && start < int(missing.size()); start += batch) {
        int n = std::min(batch, int(missing.size()) - start);
        target->SetDpi(96, 96);
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0, 0.f));
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        for (int i = 0; i < n; ++i) {
            auto l = layout(missing[start + i], 48, side, side, 3, 1, false);
            if (!l) continue;
            float x = float(i % columns * side), y = float(i / columns * side);
            clip({x, y, side, side});
            l->Draw(nullptr, renderer.Get(), x, y);
            pop();
        }
        HRESULT hr = target->EndDraw();
        target->SetDpi(96 * scale, 96 * scale);
        if (FAILED(hr)) return;
        GdiFlush();
        for (int i = 0; i < n; ++i) {
            Bitmap& b = cache.cells[missing[start + i]];
            b.width = side;
            b.height = side;
            b.pixels.resize(side * side);
            int first = i % columns * side + (i / columns * side) * width;
            auto src = static_cast<unsigned*>(pixels) + first;
            for (int y = 0; y < side; ++y)
                memcpy(b.pixels.data() + y * side, src + y * width, side * sizeof(unsigned));
            ++cache.count;
        }
    }
    cache.slowestBatch = std::max(cache.slowestBatch, GetTickCount64() - startTime);
}
void AppCore::prepareGlyphs() {
    Strings visibleCells;
    if (glyphs.light != light) {
        glyphs.cells.clear();
        glyphs.light = light;
    }
    for (auto& row : rows) {
        if (row.y + row.height <= offset) continue;
        if (listTop() + row.y - offset >= listBottom() + 6) break;
        visibleCells.push_back(row.item.value);
    }
    canvas->rasterize(glyphs, visibleCells);
}
}
