#include "core.h"
#include <bcrypt.h>
#include <wincrypt.h>
#include <fstream>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
constexpr unsigned buildNumber = 10011;
constexpr size_t maximumBinary = 32 * 1024 * 1024;
struct Algorithm {
    BCRYPT_ALG_HANDLE h = nullptr;
    explicit Algorithm(LPCWSTR name) { BCryptOpenAlgorithmProvider(&h, name, nullptr, 0); }
    ~Algorithm() {
        if (h) BCryptCloseAlgorithmProvider(h, 0);
    }
};
struct Key {
    Algorithm provider{BCRYPT_RSA_ALGORITHM};
    BCRYPT_KEY_HANDLE h = nullptr;
    ~Key() {
        if (h) BCryptDestroyKey(h);
    }
    bool load(const Str& encoded);
};
Bytes decode64(const Str& value) {
    if (value.empty() || value.size() > 4096) return {};
    DWORD n = 0;
    if (!CryptStringToBinaryW(value.c_str(), DWORD(value.size()), CRYPT_STRING_BASE64, nullptr, &n, nullptr,
                              nullptr))
        return {};
    Bytes data(n);
    if (!CryptStringToBinaryW(value.c_str(), DWORD(value.size()), CRYPT_STRING_BASE64, data.data(), &n,
                              nullptr, nullptr))
        return {};
    return data;
}
Str encode64(const Bytes& data) {
    DWORD n = 0;
    constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    if (!CryptBinaryToStringW(data.data(), DWORD(data.size()), flags, nullptr, &n)) return {};
    Str out(n, 0);
    if (!CryptBinaryToStringW(data.data(), DWORD(data.size()), flags, out.data(), &n)) return {};
    out.resize(n);
    return out;
}
bool Key::load(const Str& encoded) {
    auto data = decode64(encoded);
    BCRYPT_RSAKEY_BLOB header{};
    if (data.size() < sizeof header || !provider.h) return false;
    memcpy(&header, data.data(), sizeof header);
    if (header.Magic != BCRYPT_RSAPUBLIC_MAGIC || header.BitLength < 2048 || header.BitLength > 4096 ||
        header.cbModulus * 8 != header.BitLength || header.cbPublicExp != 3 || header.cbPrime1 ||
        header.cbPrime2 || data.size() != sizeof header + 3 + header.cbModulus ||
        memcmp(data.data() + sizeof header, "\x01\x00\x01", 3) != 0)
        return false;
    return BCryptImportKeyPair(provider.h, nullptr, BCRYPT_RSAPUBLIC_BLOB, &h, data.data(),
                               ULONG(data.size()), 0) >= 0;
}
Bytes sha(std::string_view data) {
    static Algorithm provider(BCRYPT_SHA256_ALGORITHM);
    Bytes hash(32);
    auto src = reinterpret_cast<PUCHAR>(const_cast<char*>(data.data()));
    if (!provider.h || data.size() > ULONG_MAX ||
        BCryptHash(provider.h, nullptr, 0, src, ULONG(data.size()), hash.data(), 32) < 0)
        return {};
    return hash;
}
struct Release {
    Str url, hash;
    unsigned build = 0;
};
Release verify(const Str& encoded, const Str& key) {
    if (encoded.size() > 32768) return {};
    auto data = JsonObject::Parse(encoded);
    Str manifest = data.GetNamedString(L"manifest").c_str();
    auto signature = decode64(data.GetNamedString(L"signature").c_str());
    auto hash = sha(utf8(manifest));
    Key publisher;
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    if (hash.empty() || signature.empty() || !publisher.load(key) ||
        BCryptVerifySignature(publisher.h, &padding, hash.data(), ULONG(hash.size()), signature.data(),
                              ULONG(signature.size()), BCRYPT_PAD_PKCS1) < 0)
        return {};
    auto document = JsonObject::Parse(manifest);
    if (document.GetNamedString(L"product") != L"Tinycast.Windows.x64") return {};
    Release release;
    auto number = document.GetNamedNumber(L"build");
    if (number < 1 || number > INT_MAX || floor(number) != number) return {};
    release.build = unsigned(number);
    release.url = document.GetNamedString(L"url").c_str();
    release.hash = lower(document.GetNamedString(L"sha256").c_str());
    if (!validEndpoint(release.url) || release.hash.size() != 64) return {};
    return release;
}
bool writeBinary(const fs::path& path, std::string_view binary) {
    Handle h(
        CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    DWORD written = 0;
    return h.h != INVALID_HANDLE_VALUE &&
           WriteFile(h.h, binary.data(), DWORD(binary.size()), &written, nullptr) &&
           written == binary.size() && FlushFileBuffers(h.h);
}
bool validBinary(std::string_view bytes, const Release& release) {
    if (bytes.size() < sizeof(IMAGE_DOS_HEADER) || bytes.size() > maximumBinary ||
        digest(bytes) != release.hash)
        return false;
    IMAGE_DOS_HEADER header{};
    memcpy(&header, bytes.data(), sizeof header);
    if (header.e_magic != IMAGE_DOS_SIGNATURE || header.e_lfanew < 0 ||
        size_t(header.e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > bytes.size())
        return false;
    IMAGE_NT_HEADERS64 nt{};
    memcpy(&nt, bytes.data() + header.e_lfanew, sizeof nt);
    return nt.Signature == IMAGE_NT_SIGNATURE && nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
           nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
           nt.OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI;
}
UpdateResult download(const Str& feed, const Str& key, const fs::path& dir) {
    UpdateResult result;
    result.message = L"Update server unavailable";
    if (!validEndpoint(feed) || !validUpdateKey(key)) return result;
    auto response = fetch(feed, {}, {}, 32768);
    if (response.status != 200) return result;
    result.message = L"Invalid or untrusted update";
    result.manifest = wide(response.body);
    auto release = verify(result.manifest, key);
    if (!release.build) return result;
    if (release.build <= buildNumber) {
        result.message = L"Tinycast is up to date";
        return result;
    }
    auto file = fetch(release.url, {}, {}, maximumBinary);
    if (file.status != 200 || !validBinary(file.body, release)) return result;
    auto path = dir / (L"Tinycast-" + guid() + L".pending");
    if (!writeBinary(path, file.body)) {
        result.message = L"Could not save update";
        return result;
    }
    result.file = path;
    result.version = to_wstring(release.build);
    result.message = L"Build " + result.version + L" ready on exit";
    return result;
}
}
Str digest(std::string_view bytes) {
    static constexpr wchar_t hex[] = L"0123456789abcdef";
    Str value;
    for (auto ch : sha(bytes)) {
        value += hex[ch >> 4];
        value += hex[ch & 15];
    }
    return value;
}
bool validUpdateKey(const Str& key) {
    Key publisher;
    return publisher.load(key);
}
bool applyUpdate(const UpdateResult& update, const Str& key, const fs::path& target) {
    try {
        auto release = verify(update.manifest, key);
        if (release.build <= buildNumber || update.file.empty()) return false;
        std::ifstream in(update.file, std::ios::binary | std::ios::ate);
        if (!in || size_t(in.tellg()) > maximumBinary) return false;
        std::string bytes(size_t(in.tellg()), 0);
        in.seekg(0);
        if (!in.read(bytes.data(), std::streamsize(bytes.size())) || !validBinary(bytes, release))
            return false;
        in.close();
        auto temp = target.parent_path() / (guid() + L".new");
        if (!writeBinary(temp, bytes)) return false;
        auto backup = target;
        backup += L".previous";
        if (!MoveFileExW(target.c_str(), backup.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(temp.c_str());
            return false;
        }
        if (!MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) {
            MoveFileW(backup.c_str(), target.c_str());
            DeleteFileW(temp.c_str());
            return false;
        }
        DeleteFileW(update.file.c_str());
        return true;
    } catch (...) {
        return false;
    }
}
void AppCore::checkUpdates(bool manual) {
    if (testing || updates.task.valid()) return;
    auto feed = db.get(L"feed"), key = db.get(L"updateKey");
    if (feed.empty() || !validUpdateKey(key)) {
        if (manual) navigate(Screen::Settings, L"Windows update feed");
        return;
    }
    if (!manual && !enabled(L"updates", false)) return;
    updates.status = L"Checking…";
    if (manual) report(updates.status);
    updates.task = std::async(std::launch::async, [feed, key, dir = folder, w = hwnd] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        UpdateResult result;
        try {
            result = download(feed, key, dir);
        } catch (...) {
            result.message = L"Invalid update response";
        }
        CoUninitialize();
        PostMessageW(w, updateEvent, 0, 0);
        return result;
    });
}
void AppCore::finishUpdate() {
    if (!updates.task.valid()) return;
    auto result = updates.task.get();
    updates.status = result.message;
    if (!result.file.empty()) {
        bool trusted = false;
        try {
            trusted = verify(result.manifest, db.get(L"updateKey")).build > buildNumber;
        } catch (...) {
        }
        if (!trusted) {
            DeleteFileW(result.file.c_str());
            updates.status.clear();
            return;
        }
        if (!updates.staged.file.empty()) DeleteFileW(updates.staged.file.c_str());
        if (enabled(L"updates", false))
            updates.staged = std::move(result);
        else {
            DeleteFileW(result.file.c_str());
            updates.status = L"New version available. Enable automatic updates to install.";
        }
    }
    if (visible && screen == Screen::Settings && action < 0) {
        loadSource();
        filter();
        draw();
    }
    if (visible) report(updates.status);
}
// Exercise the Windows verification and replacement path using only an ephemeral test publisher.
bool updateTest(const fs::path& dir, const Str& url, const PreviewRelease& preview) {
    Key publisher;
    if (!publisher.provider.h || BCryptGenerateKeyPair(publisher.provider.h, &publisher.h, 2048, 0) < 0 ||
        BCryptFinalizeKeyPair(publisher.h, 0) < 0)
        return false;
    DWORD n = 0;
    Bytes blob(4096), signature(512);
    if (BCryptExportKey(publisher.h, nullptr, BCRYPT_RSAPUBLIC_BLOB, blob.data(), ULONG(blob.size()), &n, 0) <
        0)
        return false;
    blob.resize(n);
    auto key = encode64(blob);
    std::ifstream file(executable(), std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    auto target = dir / L"test-update.exe";

    if (!writeBinary(target, data + "old")) return false;
    Child previous;
    if (!previous.start(target, L"--test-service mcp") ||
        WaitForSingleObject(previous.process.h, 100) != WAIT_TIMEOUT)
        return false;
    Str claim = LR"({"product":"Tinycast.Windows.x64","build":)" + to_wstring(buildNumber + 1) +
                LR"(,"url":")" + url + LR"(","sha256":")" + digest(data) + LR"("})";
    auto hash = sha(utf8(claim));
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    if (BCryptSignHash(publisher.h, &padding, hash.data(), ULONG(hash.size()), signature.data(),
                       ULONG(signature.size()), &n, BCRYPT_PAD_PKCS1) < 0)
        return false;
    signature.resize(n);
    JsonObject json;
    json.Insert(L"signature", JsonValue::CreateStringValue(encode64(signature)));
    json.Insert(L"manifest", JsonValue::CreateStringValue(claim));
    auto result = preview(key, json.Stringify().c_str(), data);
    auto staged = result.file;
    if (staged.empty() || fs::file_size(staged) != data.size()) return false;
    auto invalid = result;
    invalid.manifest = replace(invalid.manifest, to_wstring(buildNumber + 1), to_wstring(buildNumber + 2));
    if (applyUpdate(invalid, key, target) || fs::file_size(target) != data.size() + 3) return false;
    if (!writeFile(staged, L"corrupted") || applyUpdate(result, key, target) ||
        fs::file_size(target) != data.size() + 3)
        return false;
    DeleteFileW(staged.c_str());
    return writeBinary(staged, data) && applyUpdate(result, key, target) &&
           WaitForSingleObject(previous.process.h, 0) == WAIT_TIMEOUT &&
           fs::file_size(dir / L"test-update.exe.previous") == data.size() + 3 &&
           fs::file_size(target) == data.size();
}
}
