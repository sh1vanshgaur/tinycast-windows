#pragma once
#include "model.h"
#include <windows.h>
#include <wrl/client.h>
#include <filesystem>
#include <atomic>
#include <memory>
#include <thread>
#include <mutex>

struct sqlite3;
namespace tc {
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using Bytes = std::vector<unsigned char>;
using Table = std::vector<Strings>;
using std::to_wstring;

Str wide(std::string_view s);
std::string utf8(View s);
Str encode(const Str& s);
std::optional<Str> decodeUrl(Str text);
Str slug(const Str& value);
Str guid();
Str textOf(HWND w);
void eraseWord(HWND field);
Str when(const wchar_t* format, time_t time = std::time(nullptr));
Str keyName(int chord);
time_t inZone(const Str& name, tm date);
std::optional<Result> clockResult(Str q);
Str readFile(const fs::path& path, size_t limit = 2097152);
bool writeFile(const fs::path& path, View data);
fs::path executable();
fs::path localFolder();
Str processPath(HWND window);
Str processImagePath(HANDLE process);
Box bounds(HWND window);
Box area(HMONITOR monitor);
void move(HWND w, Box b);
void bring(HWND w);
bool launch(const Str& path, const Str& args = {}, const wchar_t* verb = nullptr, const Bytes& shellId = {});
bool keys(std::initializer_list<WORD> chord);
Items apps();
Items windows();
Items menus(HWND window);
bool invokeMenu(HWND window, const Item& item);
Items emojiData(int tone);
Str selectedText(HWND window);
enum class Control {
    Suspend,
    Session,
    Monitor,
    ScreenSaver,
    Lock,
    Mute,
    VolumeStep,
    Volume,
    Media,
    Desktop,
    Screenshot
};
struct SystemRequest {
    Control control;
    int value = 0;
};
struct PowerStates {
    bool known = false, sleep = false, hibernate = false;
};
PowerStates powerStates();
Str applySystem(HWND window, SystemRequest request);
std::optional<SystemRequest> systemRequest(const Str& id);

bool credential(const Str& key);
struct RateSnapshot {
    Rates quotes;
    Str date;
};
RateSnapshot parseRates(const Str& response, time_t now);
struct Db {
    sqlite3* connection = nullptr;
    Db() = default;
    ~Db();
    Db(const Db&) = delete;
    Db& operator=(const Db&) = delete;
    bool open(const fs::path& file);
    void close();
    bool exec(const char* sql, const Strings& args = {}, const void* blob = nullptr, int length = 0);
    Table query(const char* sql, const Strings& args = {});
    Str scalar(const char* sql, const Strings& args = {}, Str fallback = {});
    Bytes blob(const char* sql, const Strings& args);
    bool init();
    Str get(const Str& key, Str fallback = {});
    bool set(const Str& key, const Str& value);
};

Str exportData(Db& db, bool onlyLinks);
int importData(Db& db, const Str& text, bool onlyLinks);

struct DirectoryWatch {
    HANDLE change = INVALID_HANDLE_VALUE, wait = nullptr;
    HWND window = nullptr;
    UINT notification = 0;
    bool open(const fs::path& dir, HWND w, UINT message);
    ~DirectoryWatch();
};
struct ToolApproval;
struct Reply {
    std::shared_ptr<ToolApproval> approval;
    Table servers;
    int toolRounds = 25;
    std::mutex lock;
    Str partial;
    bool notified = false;
    std::atomic<bool> cancelled{false};
};
struct FileIndex {
    Db db;
    std::vector<std::unique_ptr<DirectoryWatch>> watches;
    bool ready = false;
    std::atomic<bool> stopped{false};
    Items search(const fs::path& root, Str query, const std::atomic<unsigned>& serial, unsigned ticket,
                 HWND window = nullptr);
};

struct Bitmap {
    int width = 0, height = 0;
    std::vector<unsigned> pixels;
};
Str recognize(const Bitmap& bitmap);
int recognizeWorker(HANDLE file);
Bitmap thumbnail(const Bytes& dib, int limit);
Str clipboardText(HWND owner);
bool copyText(HWND owner, const Str& text);
struct History {
    Db db;
    bool open(const fs::path& path);
    bool capture(HWND owner);
    bool insert(int type, const Str& body, const Bytes& data = {});
    Items list(const Str& filter);
    bool copy(HWND owner, const Item& item, bool plain);
    Str full(const Str& id);
    Bitmap preview(const Str& id);
    void prune();
};
}
