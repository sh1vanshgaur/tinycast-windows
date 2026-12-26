#include "core.h"
#include <winsqlite/winsqlite3.h>
#include <shlobj.h>

namespace tc {
namespace {
class Crawl {
    sqlite3_stmt* insert = nullptr;
    const std::atomic<bool>& stopped;

  public:
    Crawl(Db& db, const std::atomic<bool>& stop) : stopped(stop) {
        sqlite3_prepare_v2(db.connection, "INSERT INTO files VALUES(?,?,?,?)", -1, &insert, nullptr);
    }
    ~Crawl() { sqlite3_finalize(insert); }
    bool visit(const fs::path& dir, int depth = 0) {
        if (!insert || stopped) return false;
        WIN32_FIND_DATAW data{};
        auto mask = dir / L"*";
        auto search = FindFirstFileExW(mask.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr,
                                       FIND_FIRST_EX_LARGE_FETCH);
        if (search == INVALID_HANDLE_VALUE) return true;
        bool complete = true;
        do {
            if (stopped) {
                complete = false;
                break;
            }
            if (data.dwFileAttributes &
                (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT))
                continue;
            Str name = data.cFileName;
            if (name == L"." || name == L".." || name == L".git" || name == L"node_modules" ||
                name == L".venv" || name == L"__pycache__")
                continue;
            bool directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            auto folded = lower(name);
            sqlite3_bind_text16(insert, 1, name.c_str(), -1, SQLITE_STATIC);
            sqlite3_bind_text16(insert, 2, folded.c_str(), -1, SQLITE_STATIC);
            sqlite3_bind_text16(insert, 3, dir.c_str(), -1, SQLITE_STATIC);
            sqlite3_bind_int(insert, 4, directory);
            int status = sqlite3_step(insert);
            sqlite3_reset(insert);
            sqlite3_clear_bindings(insert);
            if (status != SQLITE_DONE || (directory && depth < 32 && !visit(dir / name, depth + 1))) {
                complete = false;
                break;
            }
        } while (FindNextFileW(search, &data));
        FindClose(search);
        return complete;
    }
};
}
Items FileIndex::search(const fs::path& root, Str query, const std::atomic<unsigned>& serial, unsigned ticket,
                        HWND window) {
    Items result;
    if (query.empty() || stopped || serial.load() != ticket) return result;
    if (query == L"~" || query.rfind(L"~\\", 0) == 0 || query.rfind(L"~/", 0) == 0) {
        PWSTR profile = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_DONT_VERIFY, nullptr, &profile)))
            return result;
        query = Str(profile) + query.substr(1);
        CoTaskMemFree(profile);
    }
    fs::path direct(query);
    if (direct.is_absolute()) {
        std::error_code error;
        auto status = fs::status(direct, error);
        if (!fs::exists(status)) return result;
        direct.make_preferred();
        if (!direct.has_filename() && direct != direct.root_path()) direct = direct.parent_path();
        auto path = direct.wstring();
        result.emplace_back(fs::is_directory(status) ? Kind::Folder : Kind::File, path,
                            direct.has_filename() ? direct.filename().wstring() : path, path,
                            direct.parent_path().wstring(), L"", fs::is_directory(status) ? 0xe8b7 : 0xe8a5);
        return result;
    }
    if (root.empty()) return result;
    query = lower(query);
    if (!ready) {
        if (window && watches.empty()) {
            for (auto& path : split(root.wstring(), L'|')) {
                auto watch = std::make_unique<DirectoryWatch>();
                if (!path.empty() && watch->open(path, window, watchEvent))
                    watches.push_back(std::move(watch));
            }
        }
        if (!db.open({}) || !db.exec("PRAGMA journal_mode=OFF") ||
            !db.exec("CREATE TABLE files(name TEXT,folded TEXT,parent TEXT,folder INT)") || !db.exec("BEGIN"))
            return result;
        Crawl crawl(db, stopped);
        for (auto& path : split(root.wstring(), L'|'))
            if (!path.empty() && !crawl.visit(path)) return result;
        if (!db.exec("COMMIT")) return result;
        ready = true;
    }
    if (serial.load() != ticket || stopped) return result;
    auto parts = split(replace(replace(query, L"/", L" "), L"\\", L" "), L' ');
    Strings args;
    std::string sql = "SELECT name,parent,folder FROM files WHERE ";
    for (auto& term : parts) {
        if (term.empty()) continue;
        if (!args.empty()) sql += " AND ";
        args.push_back(term);
        auto n = std::to_string(args.size());
        sql += "(instr(folded,?" + n + ")>0 OR instr(lower(parent),?" + n + ")>0)";
        if (args.size() == 8) break;
    }
    if (args.empty()) return result;
    sql += " AND (";
    for (size_t i = 1; i <= args.size(); ++i) {
        if (i > 1) sql += " OR ";
        sql += "instr(folded,?" + std::to_string(i) + ")>0";
    }
    sql += ") ORDER BY (folded=?1) DESC,(instr(folded,?1)=1) DESC,length(name),length(parent) LIMIT 200";
    struct Check {
        const std::atomic<unsigned>& value;
        unsigned expected;
        const std::atomic<bool>& stop;
    };
    Check state{serial, ticket, stopped};
    sqlite3_progress_handler(
        db.connection, 2000,
        [](void* p) {
            auto& s = *static_cast<Check*>(p);
            return (s.value.load() != s.expected || s.stop.load()) ? 1 : 0;
        },
        &state);
    auto rows = db.query(sql.c_str(), args);
    sqlite3_progress_handler(db.connection, 0, nullptr, nullptr);
    for (auto& r : rows) {
        auto path = (fs::path(r[1]) / r[0]).wstring();
        result.emplace_back(r[2] == L"1" ? Kind::Folder : Kind::File, path, r[0], path, r[1], L"",
                            r[2] == L"1" ? 0xe8b7 : 0xe8a5);
    }
    return result;
}
}

namespace tc {
bool DirectoryWatch::open(const fs::path& dir, HWND w, UINT message) {
    notification = message;
    window = w;
    change =
        FindFirstChangeNotificationW(dir.c_str(), message != calendarWatchEvent,
                                     FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                         (message == mirrorEvent || message == cloudWatchEvent ||
                                                  message == extWatchEvent || message == calendarWatchEvent
                                              ? FILE_NOTIFY_CHANGE_LAST_WRITE
                                              : 0));
    if (change == INVALID_HANDLE_VALUE) return false;
    return RegisterWaitForSingleObject(
               &wait, change,
               [](PVOID p, BOOLEAN) {
                   auto& watch = *static_cast<DirectoryWatch*>(p);
                   PostMessageW(watch.window, watch.notification, 0, 0);
               },
               this, INFINITE, WT_EXECUTEONLYONCE) != FALSE;
}
DirectoryWatch::~DirectoryWatch() {
    if (wait) UnregisterWaitEx(wait, INVALID_HANDLE_VALUE);
    if (change != INVALID_HANDLE_VALUE) FindCloseChangeNotification(change);
}
std::optional<Str> AppCore::fileTerm() const {
    if (screen != Screen::Home && screen != Screen::Files) return {};
    View text(query);
    while (!text.empty() && iswspace(text.front())) text.remove_prefix(1);
    if (screen == Screen::Home) {
        if (text.size() >= 5 && _wcsnicmp(text.data(), L"file:", 5) == 0)
            text.remove_prefix(5);
        else {
            if (!text.empty() && text.front() == L'"') text.remove_prefix(1);
            bool drive = text.size() >= 3 && iswalpha(text[0]) && text[1] == L':' &&
                         (text[2] == L'\\' || text[2] == L'/');
            if (!drive && text.substr(0, 2) != L"~\\" && text.substr(0, 2) != L"~/") return {};
        }
        if (!available(L"search-files")) return {};
    }
    auto term = trim(text);
    if (!term.empty() && term.front() == L'"') term.erase(0, 1);
    if (!term.empty() && term.back() == L'"') term.pop_back();
    return term;
}

void AppCore::openFileSearch() {
    if (screen == Screen::Home && available(L"search-files"))
        navigate(Screen::Files, fileTerm().value_or(query));
}

void AppCore::stopFiles() {
    ++serial;
    pendingFiles = false;
    found.clear();
    KillTimer(hwnd, timerWatch);
    KillTimer(hwnd, timerFiles);
    if (fileIndex) {
        fileIndex->stopped = true;
        fileIndex.reset();
    }
}

void AppCore::invalidateFiles() {
    stopFiles();
    if (auto term = fileTerm(); visible && term && !term->empty()) {
        pendingFiles = true;
        startFiles();
    }
}
}
