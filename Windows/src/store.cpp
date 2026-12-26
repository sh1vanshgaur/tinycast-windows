#include "platform.h"
#include <winsqlite/winsqlite3.h>
#include <shellapi.h>
#include <shlobj.h>
#include <fstream>

namespace tc {
Str wide(std::string_view s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    Str out(n, 0);
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}
std::string utf8(View s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}
Str encode(const Str& s) {
    constexpr auto hex = L"0123456789ABCDEF";
    Str out;
    for (unsigned char c : utf8(s)) {
        if ((c < 128 && isalnum(c)) || c == '-' || c == '_' || c == '.' || c == '~')
            out += c;
        else {
            out += L'%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}
Str guid() {
    GUID g{};
    wchar_t buf[40]{};
    CoCreateGuid(&g);
    StringFromGUID2(g, buf, 40);
    return Str(buf + 1, 36);
}
Str readFile(const fs::path& path, size_t limit) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    if (!file || size_t(file.tellg()) > limit) return {};
    std::string data(size_t(file.tellg()), 0);
    file.seekg(0);
    if (!file.read(data.data(), std::streamsize(data.size()))) return {};
    if (data.rfind("\xEF\xBB\xBF", 0) == 0) data.erase(0, 3);
    return wide(data);
}
bool writeFile(const fs::path& path, View data) {
    auto tmp = path;
    tmp += L"." + guid() + L".tmp";
    std::ofstream f(tmp, std::ios::binary);
    f << utf8(data);
    f.close();
    if (f && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(tmp.c_str());
    return false;
}
namespace {
struct Statement {
    sqlite3_stmt* s = nullptr;
    Statement(sqlite3* db, const char* sql, const Strings& args) {
        if (!db || sqlite3_prepare_v2(db, sql, -1, &s, nullptr) != SQLITE_OK) return;
        int index = 1;
        for (auto& v : args)
            sqlite3_bind_text16(s, index++, v.c_str(), int(v.size() * sizeof(wchar_t)), SQLITE_STATIC);
    }
    ~Statement() {
        if (s) sqlite3_finalize(s);
    }
};
}
Db::~Db() { close(); }
void Db::close() {
    if (connection) sqlite3_close(connection);
    connection = nullptr;
}
bool Db::open(const fs::path& file) {
    close();
    if (sqlite3_open_v2(utf8(file.wstring()).c_str(), &connection, SQLITE_OPEN_CREATE | SQLITE_OPEN_READWRITE,
                        nullptr) != SQLITE_OK) {
        close();
        return false;
    }
    sqlite3_busy_timeout(connection, 250);
    exec("PRAGMA cache_size=-1024");
    exec("PRAGMA secure_delete=FAST");
    return true;
}
bool Db::exec(const char* sql, const Strings& args, const void* data, int length) {
    Statement q(connection, sql, args);
    if (!q.s) return false;
    if (data) sqlite3_bind_blob(q.s, int(args.size() + 1), data, length, SQLITE_STATIC);
    int status = sqlite3_step(q.s);
    return status == SQLITE_DONE || status == SQLITE_ROW;
}
Table Db::query(const char* sql, const Strings& args) {
    Statement q(connection, sql, args);
    Table result;
    while (q.s && sqlite3_step(q.s) == SQLITE_ROW) {
        auto& row = result.emplace_back();
        for (int i = 0; i < sqlite3_column_count(q.s); ++i) {
            auto text = static_cast<const wchar_t*>(sqlite3_column_text16(q.s, i));
            row.emplace_back(text ? text : L"");
        }
    }
    return result;
}
Str Db::scalar(const char* sql, const Strings& args, Str fallback) {
    auto rows = query(sql, args);
    return rows.empty() ? fallback : rows.front().front();
}
Bytes Db::blob(const char* sql, const Strings& args) {
    Statement q(connection, sql, args);
    if (!q.s || sqlite3_step(q.s) != SQLITE_ROW) return {};
    auto src = static_cast<const unsigned char*>(sqlite3_column_blob(q.s, 0));
    if (!src) return {};
    return Bytes(src, src + sqlite3_column_bytes(q.s, 0));
}
bool Db::init() {
    return exec("CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY,value TEXT)") &&
           exec("CREATE TABLE IF NOT EXISTS ranking(id TEXT PRIMARY KEY,fav INTEGER DEFAULT 0,"
                "uses INTEGER DEFAULT 0,last INTEGER DEFAULT 0,chord INTEGER DEFAULT 0,"
                "hidden INTEGER DEFAULT 0,alias TEXT DEFAULT '')") &&
           exec("CREATE TABLE IF NOT EXISTS items(id TEXT PRIMARY KEY,kind INTEGER,title TEXT,body TEXT)") &&
           exec("CREATE TABLE IF NOT EXISTS alarms(id TEXT PRIMARY KEY,due INTEGER,label TEXT)") &&
           exec("CREATE TABLE IF NOT EXISTS calculations(input TEXT UNIQUE,answer TEXT)") &&
           exec("CREATE TABLE IF NOT EXISTS messages(chat TEXT,role TEXT,body TEXT)") &&
           exec("CREATE TABLE IF NOT EXISTS triggers(id TEXT PRIMARY KEY,word TEXT UNIQUE NOT NULL)") &&
           exec("CREATE TRIGGER IF NOT EXISTS removeKeyword AFTER DELETE ON items BEGIN DELETE FROM triggers "
                "WHERE id=OLD.id; END") &&
           exec("CREATE TABLE IF NOT EXISTS servers(id TEXT PRIMARY KEY,name TEXT UNIQUE,destination "
                "TEXT,args TEXT,enabled INTEGER)") &&
           exec("CREATE TABLE IF NOT EXISTS consent(url TEXT PRIMARY KEY)") &&
           exec("CREATE TABLE IF NOT EXISTS rates(code TEXT PRIMARY KEY,quote REAL)");
}
Str Db::get(const Str& key, Str fallback) {
    return scalar("SELECT value FROM settings WHERE key=?", {key}, fallback);
}
bool Db::set(const Str& key, const Str& value) {
    return exec("INSERT OR REPLACE INTO settings VALUES(?,?)", {key, value});
}

namespace {
constexpr size_t maxDib = 32 * 1024 * 1024;
struct Clipboard {
    bool opened;
    explicit Clipboard(HWND w) : opened(OpenClipboard(w) != FALSE) {}
    ~Clipboard() {
        if (opened) CloseClipboard();
    }
    Str text() {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        size_t size = h ? GlobalSize(h) : 0;
        if (!size || size > 2 * 1024 * 1024) return {};
        auto p = static_cast<const wchar_t*>(GlobalLock(h));
        if (!p) return {};
        Str out(p, wcsnlen(p, size / 2));
        GlobalUnlock(h);
        return out;
    }
    bool write(UINT format, const void* data, size_t n, bool clear = true) {
        if (!opened || !n) return false;
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
        auto p = h ? GlobalLock(h) : nullptr;
        if (!p) {
            if (h) GlobalFree(h);
            return false;
        }
        memcpy(p, data, n);
        GlobalUnlock(h);
        if ((clear && !EmptyClipboard()) || !SetClipboardData(format, h)) {
            GlobalFree(h);
            return false;
        }
        return true;
    }
};
bool valid(const BITMAPINFOHEADER& h, size_t len) {
    if (h.biSize < sizeof h || h.biSize > len || h.biPlanes != 1 || h.biWidth < 1 || h.biWidth > 32768 ||
        !h.biHeight || h.biHeight < -32768 || h.biHeight > 32768 ||
        (h.biBitCount != 24 && h.biBitCount != 32) || h.biCompression != BI_RGB || h.biClrUsed)
        return false;
    return size_t((h.biWidth * (h.biBitCount / 8) + 3) & ~3) * abs(h.biHeight) <= len - h.biSize;
}
}
Bitmap thumbnail(const Bytes& data, int limit) {
    if (data.size() < sizeof(BITMAPINFOHEADER)) return {};
    BITMAPINFOHEADER h;
    memcpy(&h, data.data(), sizeof h);
    if (!valid(h, data.size()) || limit < 1) return {};
    int w = h.biWidth, height = abs(h.biHeight);
    double scale = std::min(1., double(limit) / std::max(w, height));
    Bitmap b;
    b.width = std::max(1, int(w * scale));
    b.height = std::max(1, int(height * scale));
    b.pixels.reserve(size_t(b.width) * b.height);
    int bytes = h.biBitCount / 8, stride = (w * bytes + 3) & ~3;
    for (int y = 0; y < b.height; ++y) {
        int row = int(y / scale);
        auto line = data.data() + h.biSize + (h.biHeight < 0 ? row : height - row - 1) * stride;
        for (int x = 0; x < b.width; ++x) {
            auto p = line + int(x / scale) * bytes;
            b.pixels.push_back(0xff000000u | (p[2] << 16) | (p[1] << 8) | p[0]);
        }
    }
    return b;
}
Str clipboardText(HWND w) {
    Clipboard c(w);
    return c.opened ? c.text() : Str();
}
bool copyText(HWND w, const Str& s) {
    Clipboard c(w);
    return c.write(CF_UNICODETEXT, s.c_str(), (s.size() + 1) * 2);
}
bool History::open(const fs::path& file) {
    if (!db.open(file) || !db.exec("CREATE TABLE IF NOT EXISTS clips("
                                   "kind INT,body TEXT,stamp INT,pin INT DEFAULT 0,image BLOB)"))
        return false;
    if (!db.exec(
            "CREATE TABLE IF NOT EXISTS recognition(clip INTEGER PRIMARY KEY,token TEXT,content TEXT)") ||
        !db.exec("CREATE TRIGGER IF NOT EXISTS forgetClip AFTER DELETE ON clips BEGIN DELETE FROM "
                 "recognition WHERE clip=OLD.rowid; END") ||
        !db.exec("CREATE TRIGGER IF NOT EXISTS indexClip AFTER INSERT ON clips WHEN NEW.kind=2 BEGIN INSERT "
                 "OR REPLACE INTO recognition VALUES(NEW.rowid,hex(randomblob(16)),NULL); END") ||
        !db.exec("INSERT OR IGNORE INTO recognition SELECT rowid,hex(randomblob(16)),NULL FROM clips WHERE "
                 "kind=2"))
        return false;
    prune();
    return true;
}
void History::prune() {
    db.exec("DELETE FROM clips WHERE pin=0 AND (stamp<strftime('%s','now','-30 days') "
            "OR rowid IN (SELECT rowid FROM clips WHERE pin=0 ORDER BY rowid DESC LIMIT -1 OFFSET 500))");
    db.exec("DELETE FROM clips WHERE rowid IN (SELECT id FROM (SELECT rowid id,"
            "sum(length(image)) OVER (ORDER BY rowid DESC) total FROM clips "
            "WHERE pin=0 AND image IS NOT NULL) WHERE total>268435456)");
}
bool History::capture(HWND owner) {
    if (!db.connection || GetClipboardOwner() == owner) return true;
    Str body;
    Bytes data;
    int type = 0;
    {
        Clipboard c(owner);
        if (!c.opened) return false;
        for (auto format : {L"ExcludeClipboardContentFromMonitorProcessing", L"Clipboard Viewer Ignore",
                            L"ClipboardManagerIgnore", L"org.nspasteboard.ConcealedType"})
            if (IsClipboardFormatAvailable(RegisterClipboardFormatW(format))) return true;
        for (auto format : {L"CanIncludeInClipboardHistory", L"CanUploadToCloudClipboard"}) {
            auto id = RegisterClipboardFormatW(format);
            if (!IsClipboardFormatAvailable(id)) continue;
            auto h = GetClipboardData(id);
            if (!h || GlobalSize(h) < sizeof(DWORD)) return true;
            auto flag = static_cast<const DWORD*>(GlobalLock(h));
            if (!flag) return true;
            bool allowed = *flag != 0;
            GlobalUnlock(h);
            if (!allowed) return true;
        }
        if (IsClipboardFormatAvailable(CF_HDROP)) {
            auto drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
            if (!drop) return true;
            UINT n = std::min(DragQueryFileW(drop, 0xffffffff, nullptr, 0), 100u);
            for (UINT i = 0; i < n; ++i) {
                wchar_t path[4096]{};
                if (DragQueryFileW(drop, i, path, 4096)) {
                    if (i) body += L"\r\n";
                    body += path;
                }
            }
            type = 1;
        } else if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            body = c.text();
            auto rtf = RegisterClipboardFormatW(L"Rich Text Format");
            if (IsClipboardFormatAvailable(rtf)) {
                auto h = GetClipboardData(rtf);
                auto bytes = h ? GlobalSize(h) : 0;
                if (bytes > 0 && bytes <= 2097152) {
                    auto ptr = static_cast<const unsigned char*>(GlobalLock(h));
                    if (ptr) {
                        data.assign(ptr, ptr + bytes);
                        GlobalUnlock(h);
                    }
                }
            }
        } else if (IsClipboardFormatAvailable(CF_DIB)) {
            auto h = GetClipboardData(CF_DIB);
            auto n = h ? GlobalSize(h) : 0;
            if (n < sizeof(BITMAPINFOHEADER) || n > maxDib) return true;
            auto p = static_cast<unsigned char*>(GlobalLock(h));
            if (!p) return true;
            BITMAPINFOHEADER header;
            memcpy(&header, p, sizeof header);
            if (valid(header, n)) {
                data.assign(p, p + n);
                body = to_wstring(header.biWidth) + L" × " + to_wstring(abs(header.biHeight));
                type = 2;
            }
            GlobalUnlock(h);
        }
    }
    return insert(type, body, data);
}
bool History::insert(int type, const Str& body, const Bytes& data) {
    if (body.empty()) return true;
    Strings args{to_wstring(type), body};
    if (!db.exec("BEGIN IMMEDIATE")) return true;
    bool ok = true;
    if (!type || type == 1) {
        if (db.scalar("SELECT 1 FROM clips WHERE kind=? AND body=? AND pin=1", args) == L"1") {
            db.exec("ROLLBACK");
            return true;
        }
        ok = db.exec("DELETE FROM clips WHERE kind=? AND body=?", args);
    }
    if (ok)
        ok = db.exec("INSERT INTO clips(kind,body,stamp,image) VALUES(?,?,strftime('%s','now'),?)", args,
                     data.empty() ? nullptr : data.data(), int(data.size()));
    if (!ok || !db.exec("COMMIT")) db.exec("ROLLBACK");
    prune();
    return true;
}
Items History::list(const Str& filter) {
    Items out;
    for (auto& r : db.query("SELECT rowid,kind,substr(body,1,240),pin,image IS NOT NULL FROM clips "
                            "WHERE ?1='' OR instr(lower(body),lower(?1))>0 OR rowid IN "
                            "(SELECT clip FROM recognition WHERE instr(lower(content),lower(?1))>0) "
                            "ORDER BY pin DESC,rowid DESC LIMIT 500",
                            {filter})) {
        int kind = integer(r[1]);
        Str title = replace(replace(r[2], L"\r", L""), L"\n", L" ");
        out.emplace_back(kind == 2 ? Kind::Image
                         : kind    ? Kind::FileClip
                                   : Kind::Text,
                         r[0], kind == 2 ? L"Image  " + title : title, r[3],
                         kind == 2      ? L"Image"
                         : kind         ? L"File"
                         : r[4] == L"1" ? L"Rich Text"
                                        : L"Text",
                         L"",
                         kind == 2 ? 0xe91b
                         : kind    ? 0xe8a5
                                   : 0xe8e9);
    }
    return out;
}
Str History::full(const Str& id) { return db.scalar("SELECT body FROM clips WHERE rowid=?", {id}); }
Bitmap History::preview(const Str& id) {
    return thumbnail(db.blob("SELECT image FROM clips WHERE rowid=?", {id}), 640);
}
bool History::copy(HWND w, const Item& item, bool plain) {
    if (item.kind == Kind::Image) {
        auto data = db.blob("SELECT image FROM clips WHERE rowid=?", {item.id});
        Clipboard c(w);
        return c.write(CF_DIB, data.data(), data.size());
    }
    auto s = full(item.id);
    if (s.empty()) return false;
    if (item.kind == Kind::Text && !plain) {
        auto data = db.blob("SELECT image FROM clips WHERE kind=0 AND rowid=?", {item.id});
        Clipboard clip(w);
        if (!clip.write(CF_UNICODETEXT, s.c_str(), (s.size() + 1) * 2)) return false;
        if (!data.empty())
            clip.write(RegisterClipboardFormatW(L"Rich Text Format"), data.data(), data.size(), false);
        return true;
    }
    if (item.kind != Kind::FileClip || plain) return copyText(w, s);
    s = replace(s, L"\r\n", View(L"\0", 1));
    s += L'\0';
    Bytes bytes(sizeof(DROPFILES) + (s.size() + 1) * 2);
    DROPFILES drop{};
    drop.pFiles = sizeof drop;
    drop.fWide = TRUE;
    memcpy(bytes.data(), &drop, sizeof drop);
    memcpy(bytes.data() + sizeof drop, s.c_str(), (s.size() + 1) * 2);
    Clipboard c(w);
    return c.write(CF_HDROP, bytes.data(), bytes.size());
}
}
