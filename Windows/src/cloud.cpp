#include "core.h"
#include <winsqlite/winsqlite3.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
struct Record {
    Str id, title, body;
    bool deleted = false;
    Str encode() const {
        JsonObject obj;
        obj.Insert(L"id", JsonValue::CreateStringValue(id));
        obj.Insert(L"title", JsonValue::CreateStringValue(title));
        obj.Insert(L"body", JsonValue::CreateStringValue(body));
        obj.Insert(L"deleted", JsonValue::CreateBooleanValue(deleted));
        return obj.Stringify().c_str();
    }
    bool note() const { return id.rfind(L"note:", 0) == 0; }
    bool settings() const { return id == L"display"; }
    Str key() const { return id.substr(id.find(L':') + 1); }
    Str kind() const { return to_wstring(int(id.rfind(L"link:", 0) == 0 ? Kind::Link : Kind::Snippet)); }
    bool safe() const {
        if (id.size() > 175 || title.size() > 256 || body.size() > 1048576 ||
            title.find_first_of(L"\r\n") != Str::npos)
            return false;
        if (deleted && (!title.empty() || !body.empty())) return false;
        if (settings()) return !deleted;
        auto name = key();
        if (note()) {
            if (name.size() < 4 || name.find_first_of(L"\\/:*?\"<>|\r\n") != Str::npos ||
                lower(name.substr(name.size() - 3)) != L".md")
                return false;
            auto base = lower(trim(name.substr(0, name.find(L'.'))));
            if (base.empty() || base == L"con" || base == L"prn" || base == L"aux" || base == L"nul" ||
                (base.rfind(L"com", 0) == 0 && base.size() == 4) ||
                (base.rfind(L"lpt", 0) == 0 && base.size() == 4))
                return false;
            return true;
        }
        if (name.size() != 36 || name.find_first_not_of(L"0123456789abcdefABCDEF-") != Str::npos ||
            (!deleted && title.empty()))
            return false;
        if (id.rfind(L"snippet:", 0) == 0) return true;
        if (id.rfind(L"link:", 0) != 0) return false;
        auto url = lower(body);
        return deleted || ((url.rfind(L"https://", 0) == 0 || url.rfind(L"http://", 0) == 0) &&
                           url.find_first_of(L"\r\n\\") == Str::npos &&
                           url.find(L"{clipboard") == Str::npos && url.find(L"{selection") == Str::npos);
    }
};
bool noLink(const fs::path& path) {
    // Cloud Files placeholders are reparse points, ordinary symlinks and junctions are not allowed.
    WIN32_FIND_DATAW info{};
    HANDLE h = FindFirstFileW(path.c_str(), &info);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    FindClose(h);
    return !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || (info.dwReserved0 & 0x20000000) == 0;
}
Str hashRecord(const Str& data) {
    auto hash = digest(utf8(data));
    if (hash.empty()) throw std::runtime_error("digest");
    return hash;
}
Str fileKey(const Str& id) { return hashRecord(lower(id)); }
Record decode(const Str& text) {
    auto obj = JsonObject::Parse(text);
    auto get = [&](const wchar_t* field) {
        auto value = obj.GetNamedString(field);
        Str str(value.c_str());
        if (value.size() != str.size()) throw winrt::hresult_invalid_argument();
        return str;
    };
    return {get(L"id"), get(L"title"), get(L"body"), obj.GetNamedBoolean(L"deleted")};
}
Record localRecord(Db& db, const fs::path& profile, const Str& id) {
    Record item{id, {}, {}, false};
    if (item.settings())
        item.body = displaySettings(db);
    else if (item.note()) {
        auto path = profile / L"Notes" / item.key();
        if (!noLink(path)) throw winrt::hresult_invalid_argument();
        item.deleted = !fs::exists(path);
        if (!item.deleted) {
            item.body = readFile(path);
            if (item.body.empty() && fs::file_size(path) > 3) throw winrt::hresult_invalid_argument();
        }
    } else {
        auto rows = db.query("SELECT title,body FROM items WHERE id=? AND kind=?", {item.key(), item.kind()});
        if (sqlite3_errcode(db.connection) != SQLITE_OK) throw std::runtime_error("read");
        item.deleted = rows.empty();
        if (!rows.empty()) {
            item.title = rows[0][0];
            item.body = rows[0][1];
        }
    }
    return item;
}
bool install(Db& db, const fs::path& profile, const Record& record, const Record& local) {
    if (record.settings()) return applyDisplay(db, record.body);
    auto key = record.key();
    if (record.note()) {
        auto path = profile / L"Notes" / key;
        if (!noLink(path)) return false;
        if (record.deleted) {
            if (local.deleted) return true;
            auto dir = profile / L"Trash";
            fs::create_directories(dir);
            return MoveFileW(path.c_str(), (dir / (guid() + L"-" + key)).c_str()) != FALSE;
        }
        return writeFile(path, record.body);
    }
    // Never overwrite a local command or change text behind a registered expansion keyword.
    if (!db.scalar("SELECT word FROM triggers WHERE id=?", {key}).empty() ||
        sqlite3_errcode(db.connection) != SQLITE_OK)
        return false;
    if (record.deleted)
        return local.deleted || (db.exec("DELETE FROM items WHERE id=? AND kind=? AND title=? AND body=? AND "
                                         "NOT EXISTS (SELECT 1 FROM triggers WHERE id=?)",
                                         {key, record.kind(), local.title, local.body, key}) &&
                                 sqlite3_changes(db.connection) == 1);
    if (!db.scalar("SELECT id FROM items WHERE id<>? AND kind=? AND title=? COLLATE NOCASE",
                   {key, record.kind(), record.title})
             .empty())
        return false;
    if (local.deleted)
        return db.exec("INSERT INTO items VALUES(?,?,?,?)", {key, record.kind(), record.title, record.body});
    return db.exec("UPDATE items SET title=?,body=? WHERE id=? AND kind=? AND title=? AND body=? AND NOT "
                   "EXISTS (SELECT 1 FROM triggers WHERE id=?)",
                   {record.title, record.body, key, record.kind(), local.title, local.body, key}) &&
           sqlite3_changes(db.connection) == 1;
}
}
CloudResult mergeCloud(const fs::path& profile, const fs::path& remote, const std::atomic<bool>& stop) {
    CloudResult result;
    try {
        Db db;
        if (!db.open(profile / L"Tinycast.db") ||
            !db.exec("CREATE TABLE IF NOT EXISTS synced(location TEXT,id TEXT,hash TEXT,PRIMARY "
                     "KEY(location,id))"))
            throw std::runtime_error("db");
        fs::create_directories(remote);
        if (!noLink(remote) || !noLink(profile / L"Notes")) throw std::runtime_error("directory");
        auto location = hashRecord(lower(remote.wstring()));
        Values ids;
        ids[fileKey(L"display")] = L"display";
        for (auto& entry : fs::directory_iterator(profile / L"Notes")) {
            auto name = entry.path().filename().wstring();
            if (lower(entry.path().extension().wstring()) == L".md") {
                auto id = L"note:" + name;
                ids[fileKey(id)] = id;
            }
            if (ids.size() > 10000) throw std::runtime_error("limit");
        }
        auto kinds = Strings{to_wstring(int(Kind::Link)), to_wstring(int(Kind::Snippet))};
        for (auto& row : db.query("SELECT id,kind FROM items WHERE kind IN (?,?) LIMIT 10001", kinds)) {
            Str id = (row[1] == kinds[0] ? L"link:" : L"snippet:") + row[0];
            ids[fileKey(id)] = id;
        }
        for (auto& entry : fs::directory_iterator(remote)) {
            auto key = entry.path().stem().wstring();
            if (entry.path().extension() == L".json" && key.size() == 64 &&
                key.find_first_not_of(L"0123456789abcdef") == Str::npos)
                ids.try_emplace(key, L"");
            if (ids.size() > 10000) throw std::runtime_error("limit");
        }
        for (auto& [key, id] : ids) {
            if (stop) break;
            try {
                auto path = remote / (key + L".json");
                if (!noLink(path)) throw winrt::hresult_invalid_argument();
                bool exists = fs::exists(path);
                Str text = exists ? readFile(path, 6291456) : Str{};
                Record other{};
                if (exists) {
                    other = decode(text);
                    if (!other.safe() || fileKey(other.id) != key || (!id.empty() && other.id != id))
                        throw winrt::hresult_invalid_argument();
                    id = other.id;
                }
                if (id.empty()) continue;
                if (!exists && id.rfind(L"note:", 0) == 0 && !Record{id, {}, {}, false}.safe()) continue;
                auto local = localRecord(db, profile, id);
                if (!local.safe()) {
                    if (exists) ++result.failed;
                    continue;
                }
                auto data = local.encode();
                auto localHash = hashRecord(data), otherHash = exists ? hashRecord(other.encode()) : Str{};
                auto last = db.scalar("SELECT hash FROM synced WHERE location=? AND id=?", {location, id});
                Str next = localHash;
                if (stop) break;
                if (localHash != otherHash) {
                    if (!exists || otherHash == last) {
                        if (local.deleted && !exists) continue;
                        if ((exists && readFile(path, 6291456) != text) || (!exists && fs::exists(path)) ||
                            !writeFile(path, data)) {
                            ++result.failed;
                            continue;
                        }
                        ++result.uploads;
                    } else {
                        if (last.empty() && other.deleted && !local.deleted) {
                            ++result.conflicts;
                            continue;
                        }
                        bool conflict = !local.deleted && localHash != last && !local.settings();
                        if ((conflict || other.deleted) && !local.deleted) {
                            auto backup = profile / L"Sync Recovery";
                            fs::create_directories(backup);
                            if (!writeFile(backup / (guid() + L".json"), data)) {
                                ++result.failed;
                                continue;
                            }
                            if (conflict) ++result.conflicts;
                        }
                        if (stop || localRecord(db, profile, id).encode() != data ||
                            !install(db, profile, other, local)) {
                            ++result.failed;
                            continue;
                        }
                        next = otherHash;
                        ++result.downloads;
                    }
                }
                if (next != last &&
                    !db.exec("INSERT OR REPLACE INTO synced VALUES(?,?,?)", {location, id, next}))
                    ++result.failed;
            } catch (...) {
                ++result.failed;
            }
        }
    } catch (...) {
        result.error = L"Sync folder or profile unavailable";
    }
    return result;
}
void AppCore::disconnect() {
    KillTimer(hwnd, timerSync);
    cloud.remote.reset();
    cloud.notes.reset();
    cloud.location.clear();
    cloud.dirty = false;
    if (cloud.stop) *cloud.stop = true;
    cloud.status.clear();
}
void AppCore::queueSync() {
    if (testing || !enabled(L"cloud", false)) return;
    cloud.dirty = true;
    SetTimer(hwnd, timerSync, 1200, nullptr);
}
void AppCore::syncCloud(bool setup) {
    if (testing) return;
    if (!enabled(L"cloud", false) || db.get(L"cloudFolder").empty()) {
        if (!setup) navigate(Screen::Settings, L"Cloud Sync");
        return;
    }
    if (cloud.task.valid() || !editors.empty()) {
        cloud.dirty = true;
        return;
    }
    KillTimer(hwnd, timerSync);
    cloud.dirty = false;
    cloud.location = fs::path(db.get(L"cloudFolder")) / L"Tinycast Sync";
    cloud.remote = std::make_unique<DirectoryWatch>();
    cloud.notes = std::make_unique<DirectoryWatch>();
    cloud.remote->open(cloud.location, hwnd, cloudWatchEvent);
    cloud.notes->open(folder / L"Notes", hwnd, cloudWatchEvent);
    cloud.stop = std::make_shared<std::atomic<bool>>(false);
    cloud.status = L"Syncing…";
    cloud.task =
        std::async(std::launch::async, [profile = folder, dir = cloud.location, stop = cloud.stop, w = hwnd] {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            auto result = mergeCloud(profile, dir, *stop);
            CoUninitialize();
            PostMessageW(w, cloudReadyEvent, 0, 0);
            return result;
        });
}
void AppCore::finishSync() {
    if (!cloud.task.valid()) return;
    auto r = cloud.task.get();
    if (!enabled(L"cloud", false)) return;
    if (*cloud.stop) {
        syncCloud(true);
        return;
    }
    if (!cloud.remote || cloud.remote->change == INVALID_HANDLE_VALUE) {
        cloud.remote = std::make_unique<DirectoryWatch>();
        cloud.remote->open(cloud.location, hwnd, cloudWatchEvent);
    }
    cloud.status = !r.error.empty() ? r.error
                                    : when(L"%H:%M") + L"   ↑ " + to_wstring(r.uploads) + L"   ↓ " +
                                          to_wstring(r.downloads);
    if (r.failed) cloud.status += L"   " + to_wstring(r.failed) + L" skipped";
    if (r.conflicts) cloud.status += L"   " + to_wstring(r.conflicts) + L" conflicts";
    if (r.downloads) {
        readSettings();
        buildCatalog();
        mirrorChanged();
    }
    if (visible && action < 0 &&
        (screen == Screen::Settings || screen == Screen::Home || screen == Screen::Notes ||
         screen == Screen::Links || screen == Screen::Snippets)) {
        int saved = selected;
        loadSource();
        filter();
        resize();
        select(saved);
        draw();
        if (r.conflicts) report(L"Conflicts saved under Sync Recovery");
    }
    if (cloud.dirty) queueSync();
}
}
