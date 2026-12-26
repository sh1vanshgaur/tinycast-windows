#include "core.h"
#include <shlobj.h>
#include <shellapi.h>

namespace tc {
namespace {
Bitmap loadIcon(IWICImagingFactory* factory, const Str& path, const Bytes& pidl) {
    SHFILEINFOW info{};
    PIDLIST_ABSOLUTE parsed = nullptr;
    if (pidl.empty() && FAILED(SHParseDisplayName(path.c_str(), nullptr, &parsed, 0, nullptr))) return {};
    auto id = pidl.empty() ? reinterpret_cast<LPCWSTR>(parsed) : reinterpret_cast<LPCWSTR>(pidl.data());
    SHGetFileInfoW(id, 0, &info, sizeof info, SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON);
    CoTaskMemFree(parsed);
    if (!info.hIcon) return {};
    ComPtr<IWICBitmap> src;
    auto result = factory->CreateBitmapFromHICON(info.hIcon, &src);
    DestroyIcon(info.hIcon);
    if (FAILED(result)) return {};
    UINT w = 0, h = 0;
    if (FAILED(src->GetSize(&w, &h)) || !w || !h || w > 256 || h > 256) return {};
    ComPtr<IWICBitmapScaler> scale;
    IWICBitmapSource* image = src.Get();
    if (w > 48 || h > 48) {
        if (FAILED(factory->CreateBitmapScaler(&scale)) ||
            FAILED(scale->Initialize(image, 48, 48, WICBitmapInterpolationModeFant)))
            return {};
        w = h = 48;
        image = scale.Get();
    }
    ComPtr<IWICFormatConverter> converted;
    if (FAILED(factory->CreateFormatConverter(&converted)) ||
        FAILED(converted->Initialize(image, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr,
                                     0, WICBitmapPaletteTypeCustom)))
        return {};
    Bitmap icon;
    icon.width = int(w);
    icon.height = int(h);
    icon.pixels.resize(w * h);
    if (FAILED(converted->CopyPixels(nullptr, 4 * w, 4 * w * h, reinterpret_cast<BYTE*>(icon.pixels.data()))))
        return {};
    return icon;
}
}
void AppCore::requestIcons() {
    // Only request the current viewport. A newer query replaces the queued
    // requests while one batch is in flight. Direct2D stays on the UI thread.
    if (iconJob.valid() || !canvas || canvas->pendingIcons.empty()) return;
    iconJob = std::async(std::launch::async, [w = hwnd, requests = canvas->pendingIcons] {
        ShellIcons loaded;
        HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        {
            ComPtr<IWICImagingFactory> factory;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
            for (auto& [path, pidl] : requests) {
                auto& slot = loaded[path];
                if (factory) slot.image = loadIcon(factory.Get(), path, pidl);
                slot.lastUse = GetTickCount64();
            }
        }
        if (SUCCEEDED(init)) CoUninitialize();
        PostMessageW(w, iconsEvent, 0, 0);
        return loaded;
    });
}
void AppCore::finishIcons() {
    if (!iconJob.valid()) return;
    auto loaded = iconJob.get();
    bool redraw = false;
    for (auto& [path, entry] : loaded) {
        if (canvas && canvas->pendingIcons.count(path)) redraw = true;
        iconCache.insert_or_assign(path, std::move(entry));
    }
    // At most 432 KiB of uncompressed icon pixels between openings.
    while (iconCache.size() > 48) {
        auto oldest = std::min_element(iconCache.begin(), iconCache.end(), [](const auto& a, const auto& b) {
            return a.second.lastUse < b.second.lastUse;
        });
        iconCache.erase(oldest);
    }
    if (redraw)
        draw();
    else
        requestIcons();
}
}
