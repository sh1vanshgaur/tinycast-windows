#include "core.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

namespace tc {
namespace {
constexpr int limit = 1536;
struct Shared {
    int width, height;
    unsigned pixels[limit * limit];
    wchar_t result[65536];
};
struct File {
    HANDLE handle;
    ~File() {
        if (handle) CloseHandle(handle);
    }
};
struct Mapping {
    Shared* data;
    explicit Mapping(HANDLE file)
        : data(static_cast<Shared*>(MapViewOfFile(file, FILE_MAP_WRITE, 0, 0, sizeof(Shared)))) {}
    ~Mapping() {
        if (data) UnmapViewOfFile(data);
    }
};
}

int recognizeWorker(HANDLE file) {
    using namespace winrt::Windows::Graphics::Imaging;
    using namespace winrt::Windows::Media::Ocr;
    using namespace winrt::Windows::Storage::Streams;
    Mapping mapping(file);
    auto page = mapping.data;
    if (!page) return 1;
    int width = page->width, height = page->height;
    if (width <= 0 || height <= 0 || width > limit || height > limit) return 1;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        auto engine = OcrEngine::TryCreateFromUserProfileLanguages();
        if (!engine) return 1;
        DataWriter writer;
        auto start = reinterpret_cast<const uint8_t*>(page->pixels);
        writer.WriteBytes(winrt::array_view<const uint8_t>(start, start + width * height * 4));
        auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(writer.DetachBuffer(), BitmapPixelFormat::Bgra8,
                                                           width, height, BitmapAlphaMode::Ignore);
        auto recognized = engine.RecognizeAsync(bitmap).get();
        Str text;
        for (const auto& line : recognized.Lines()) {
            if (!text.empty()) text += L"\r\n";
            text += line.Text().c_str();
            if (text.size() >= 65536) return 1;
        }
        wcscpy_s(page->result, text.c_str());
        return 0;
    } catch (winrt::hresult_error const&) {
        return 1;
    }
}

Str recognize(const Bitmap& bitmap) {
    if (bitmap.width < 1 || bitmap.height < 1 || bitmap.width > limit || bitmap.height > limit ||
        bitmap.pixels.size() != size_t(bitmap.width * bitmap.height))
        return {};
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    File file{
        CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE, 0, sizeof(Shared), nullptr)};
    if (!file.handle) return {};
    Mapping shared(file.handle);
    if (!shared.data) return {};
    shared.data->width = bitmap.width;
    shared.data->height = bitmap.height;
    memcpy(shared.data->pixels, bitmap.pixels.data(), bitmap.pixels.size() * 4);
    auto exe = executable();
    Str cmd = L"\"" + exe.wstring() + L"\" --ocr " + to_wstring(reinterpret_cast<UINT_PTR>(file.handle));
    STARTUPINFOEXW info{};
    info.StartupInfo.cb = sizeof info;
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    Bytes bytes(size);
    info.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(bytes.data());
    if (!InitializeProcThreadAttributeList(info.lpAttributeList, 1, 0, &size)) return {};
    PROCESS_INFORMATION proc{};
    bool created = UpdateProcThreadAttribute(info.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                             &file.handle, sizeof(HANDLE), nullptr, nullptr) &&
                   CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                  EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr,
                                  &info.StartupInfo, &proc);
    DeleteProcThreadAttributeList(info.lpAttributeList);
    if (!created) return {};
    File process{proc.hProcess}, thread{proc.hThread};
    if (WaitForSingleObject(process.handle, 15000) != WAIT_OBJECT_0) return {};
    return Str(shared.data->result, wcsnlen(shared.data->result, 65536));
}
}

namespace tc {
void AppCore::indexImage(Str id) {
    if (!capture || !history.db.connection) return;
    bool manual = !id.empty();
    if (ocrJob.valid()) {
        if (manual) report(L"Text recognition is running");
        return;
    }
    if (!manual)
        id = history.db.scalar(
            "SELECT clip FROM recognition WHERE clip=(SELECT max(rowid) FROM clips) AND content IS NULL");
    if (id.empty()) return;
    if (manual) {
        auto text = history.db.scalar("SELECT content FROM recognition WHERE clip=?", {id});
        if (!text.empty()) {
            report(writeClipboard(text) ? L"Text copied" : L"Clipboard is busy");
            return;
        }
    }
    ocrToken = history.db.scalar("SELECT token FROM recognition WHERE clip=?", {id});
    if (ocrToken.empty()) return;
    ocrDestination = manual ? id : Str{};
    ocrId = id;
    auto data = history.db.blob("SELECT image FROM clips WHERE rowid=? AND kind=2", {id});
    ocrJob = std::async(std::launch::async, [w = hwnd, image = std::move(data)] {
        auto result = recognize(thumbnail(image, 1536));
        PostMessageW(w, ocrEvent, 0, 0);
        return result;
    });
    if (manual) report(L"Recognizing text…");
}
void AppCore::finishImage() {
    if (!ocrJob.valid()) return;
    auto result = ocrJob.get();
    if (!capture || !history.db.connection || ocrToken.empty()) return;
    if (ocrToken == history.db.scalar("SELECT token FROM recognition WHERE clip=?", {ocrId})) {
        history.db.exec("UPDATE recognition SET content=? WHERE clip=? AND token=?",
                        {result, ocrId, ocrToken});
        if (visible && screen == Screen::Clipboard && current() && current()->id == ocrDestination) {
            if (result.empty())
                report(L"No text found. Check Windows OCR language support.");
            else
                report(writeClipboard(result) ? L"Text copied" : L"Clipboard is busy");
        } else if (visible && screen == Screen::Clipboard && action < 0 && !query.empty()) {
            loadSource();
            filter();
            draw();
        }
    }
    ocrDestination.clear();
    if (enabled(L"ocr", false)) indexImage();
}
}
