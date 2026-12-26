#include "core.h"
#include <shlwapi.h>
#include <msopc.h>
#include <xmllite.h>
#include <d3d11.h>
#include <windows.data.pdf.interop.h>
#include <fstream>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Data.Pdf.h>
#pragma comment(lib, "xmllite.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "windows.data.pdf.lib")
#pragma comment(lib, "delayimp.lib")

namespace tc {
namespace {
constexpr size_t maxText = 16384;

Str readWord(const fs::path& file) {
    ComPtr<IOpcFactory> factory;
    ComPtr<IStream> stream, content;
    ComPtr<IOpcPackage> package;
    ComPtr<IOpcPartSet> parts;
    ComPtr<IOpcPartUri> uri;
    ComPtr<IOpcPart> part;
    ComPtr<IXmlReader> xml;
    if (FAILED(
            CoCreateInstance(__uuidof(OpcFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(SHCreateStreamOnFileEx(file.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr,
                                      &stream)) ||
        FAILED(factory->ReadPackageFromStream(stream.Get(), OPC_READ_DEFAULT, &package)) ||
        FAILED(package->GetPartSet(&parts)) || FAILED(factory->CreatePartUri(L"/word/document.xml", &uri)) ||
        FAILED(parts->GetPart(uri.Get(), &part)) || FAILED(part->GetContentStream(&content)) ||
        FAILED(
            CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void**>(xml.GetAddressOf()), nullptr)) ||
        FAILED(xml->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
        FAILED(xml->SetInput(content.Get())))
        return {};
    STATSTG stats{};
    if (FAILED(content->Stat(&stats, STATFLAG_NONAME)) || stats.cbSize.QuadPart > 8388608) return {};
    Str text;
    XmlNodeType type{};
    bool inside = false;
    int budget = 100000;
    while (--budget && text.size() <= maxText && xml->Read(&type) == S_OK) {
        const wchar_t* value = nullptr;
        UINT length = 0;
        if (type == XmlNodeType_Element || type == XmlNodeType_EndElement) {
            if (FAILED(xml->GetLocalName(&value, &length))) break;
            View name(value, length);
            inside = type == XmlNodeType_Element && name == L"t";
            if (type == XmlNodeType_EndElement && name == L"p") text += L"\n";
        } else if (inside && type == XmlNodeType_Text && SUCCEEDED(xml->GetValue(&value, &length)))
            text.append(value, std::min<size_t>(length, maxText + 1 - text.size()));
    }
    return text;
}

Str readPrefix(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    std::string bytes(65536, 0);
    if (!stream) return {};
    stream.read(bytes.data(), std::streamsize(bytes.size()));
    bytes.resize(size_t(stream.gcount()));
    if (bytes.rfind("\xff\xfe", 0) == 0) {
        Str result((bytes.size() - 2) / 2, 0);
        memcpy(result.data(), bytes.data() + 2, result.size() * 2);
        return result;
    }
    if (bytes.find('\0') != std::string::npos) return {};
    if (bytes.rfind("\xef\xbb\xbf", 0) == 0) bytes.erase(0, 3);
    return wide(bytes);
}

Bitmap renderPage(const winrt::Windows::Data::Pdf::PdfPage& page) {
    auto size = page.Size();
    if (!(size.Width > 0 && size.Height > 0)) return {};
    double factor = 1100. / std::max(size.Width, size.Height);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = std::max(1u, unsigned(size.Width * factor));
    desc.Height = std::max(1u, unsigned(size.Height * factor));
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    // An explicit software device avoids a display driver crash during PDF renderer teardown.
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IPdfRendererNative> renderer;
    ComPtr<ID3D11Texture2D> target, copy;
    ComPtr<IDXGISurface> surface;
    auto params = PdfRenderParams({}, desc.Width, desc.Height);
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)) ||
        FAILED(device.As(&dxgi)) || FAILED(PdfCreateRenderer(dxgi.Get(), &renderer)) ||
        FAILED(device->CreateTexture2D(&desc, nullptr, &target)) || FAILED(target.As(&surface)) ||
        FAILED(renderer->RenderPageToSurface(page.as<IUnknown>().get(), surface.Get(), {}, &params)))
        return {};

    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &copy))) return {};
    context->CopyResource(copy.Get(), target.Get());
    Bitmap result;
    result.width = int(desc.Width);
    result.height = int(desc.Height);
    result.pixels.resize(size_t(desc.Width) * desc.Height);
    D3D11_MAPPED_SUBRESOURCE pixels{};
    if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &pixels))) return {};
    for (UINT y = 0; y < desc.Height; ++y)
        memcpy(result.pixels.data() + y * desc.Width, static_cast<BYTE*>(pixels.pData) + y * pixels.RowPitch,
               desc.Width * 4);
    context->Unmap(copy.Get(), 0);
    return result;
}

Bitmap render(const fs::path& path, bool pdf, Str& info) {
    using namespace winrt::Windows::Graphics::Imaging;
    using namespace winrt::Windows::Storage;
    using namespace winrt::Windows::Storage::Streams;
    using namespace winrt::Windows::Data::Pdf;
    auto file = StorageFile::GetFileFromPathAsync(path.wstring()).get();
    if (pdf) {
        auto doc = PdfDocument::LoadFromFileAsync(file).get();
        if (!doc.PageCount()) return {};
        auto page = doc.GetPage(0);
        auto bitmap = renderPage(page);
        page.Close();
        info += L"   ·   1 / " + to_wstring(doc.PageCount());
        return bitmap;
    }
    auto stream = file.OpenAsync(FileAccessMode::Read).get();
    auto decoder = BitmapDecoder::CreateAsync(stream).get();
    auto w = decoder.PixelWidth(), h = decoder.PixelHeight();
    if (!w || !h || w > 24000 || h > 24000 || uint64_t(w) * h > 48000000) return {};
    auto factor = std::min(1., 1100. / std::max(w, h));
    BitmapTransform transform;
    transform.ScaledWidth(std::max(1u, unsigned(w * factor)));
    transform.ScaledHeight(std::max(1u, unsigned(h * factor)));
    auto pixels = decoder
                      .GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied, transform,
                                         ExifOrientationMode::IgnoreExifOrientation,
                                         ColorManagementMode::DoNotColorManage)
                      .get()
                      .DetachPixelData();
    Bitmap b;
    b.width = int(transform.ScaledWidth());
    b.height = int(transform.ScaledHeight());
    if (pixels.size() != size_t(b.width * b.height * 4)) return {};
    b.pixels.resize(size_t(b.width * b.height));
    memcpy(b.pixels.data(), pixels.data(), pixels.size());
    info += L"   ·   " + to_wstring(w) + L" × " + to_wstring(h);
    return b;
}

LookResult readPreview(const fs::path& file) {
    LookResult result;
    auto ext = lower(file.extension().wstring());
    auto attributes = GetFileAttributesW(file.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS |
                       FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_DIRECTORY)))
        return result;
    std::error_code ec;
    auto bytes = fs::file_size(file, ec);
    if (ec) return result;
    result.info = ext + L"   ·   " + to_wstring((bytes + 1023) / 1024) + L" KiB";
    if (ext == L".pdf" || ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".gif" ||
        ext == L".bmp" || ext == L".webp" || ext == L".tif" || ext == L".tiff") {
        if (bytes <= 33554432) result.image = render(file, ext == L".pdf", result.info);
    } else if (ext == L".docx") {
        if (bytes <= 16777216) result.text = readWord(file);
    } else
        result.text = readPrefix(file);
    if (result.text.size() > maxText) {
        result.text.resize(maxText);
        if (IS_HIGH_SURROGATE(result.text.back())) result.text.pop_back();
        result.text += L"…";
    }
    return result;
}
}

void AppCore::closeLook() {
    if (!looking) return;
    ++lookGeneration;
    looking = lookSpace = false;
    look = {};
    lookPath.clear();
    previewBlock = {};
    previewScroll = previewMax = 0;
}

void AppCore::startLook(bool space) {
    if (!current() || current()->kind != Kind::File) return;
    closeLook();
    looking = true;
    lookSpace = space;
    previewBlock = {};
    previewScroll = previewMax = 0;
    lookPath = current()->value;
    ++lookGeneration;
    if (!lookJob.valid()) {
        lookTicket = lookGeneration;
        lookJob = std::async(std::launch::async, [w = hwnd, path = lookPath] {
            LookResult result;
            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                struct Apartment {
                    ~Apartment() { winrt::uninit_apartment(); }
                } apartment;
                result = readPreview(path);
            } catch (...) {
            }
            PostMessageW(w, lookReady, 0, 0);
            return result;
        });
    }
    draw();
}

void AppCore::finishLook() {
    if (!lookJob.valid()) return;
    auto data = lookJob.get();
    if (!visible || !looking || !current() || current()->value != lookPath) return;
    if (lookTicket != lookGeneration) {
        startLook(lookSpace);
        return;
    }
    look = std::move(data);
    if (look.image.pixels.empty() && look.text.empty()) look.text = tr(L"Preview unavailable");
    previewBlock = {};
    draw();
}

void AppCore::drawLook(Canvas& c) {
    if (!current()) return;
    c.rect({12, 58, 726, 355}, 16, c.ink, .04f);
    c.icon(*current(), 24, 67, 1.f, true);
    c.text(current()->title, {58, 60, 434, 40}, 14, .95f);
    c.text(look.info, {494, 60, 228, 40}, 12, .62f, 1, 2);
    if (lookJob.valid())
        c.text(tr(L"Loading preview…"), {28, 104, 694, 292}, 16, .65f, 1, 1);
    else if (!look.image.pixels.empty())
        c.image(look.image, {24, 103, 702, 296});
    else {
        c.measure(previewBlock, look.text, 680);
        previewMax = std::max(0.f, previewBlock.height - 290);
        c.clip({27, 103, 695, 290});
        c.paragraph(previewBlock, 31, 103 - previewScroll);
        c.pop();
        c.scrollbar(726, 104, 290, previewBlock.height, previewScroll);
    }
}
}
