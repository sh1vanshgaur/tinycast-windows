#include "core.h"
#include <shobjidl.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
const Strings preferences{L"accent",  L"animations", L"transparency", L"theme", L"compact",
                          L"widgets", L"columns",    L"tone",         L"gap",   L"size",
                          L"cards",   L"language",   L"joinLead"};
fs::path chooseFile(HWND owner, bool saving, bool links) {
    ComPtr<IFileDialog> dialog;
    if (FAILED(CoCreateInstance(saving ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return {};
    COMDLG_FILTERSPEC filter{L"JSON document", L"*.json"};
    dialog->SetFileTypes(1, &filter);
    dialog->SetDefaultExtension(L"json");
    FILEOPENDIALOGOPTIONS options{};
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT | FOS_NOCHANGEDIR);
    if (saving) dialog->SetFileName(links ? L"Quicklinks.json" : L"Tinycast-Windows.json");
    if (FAILED(dialog->Show(owner))) return {};
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return {};
    fs::path result(path);
    CoTaskMemFree(path);
    return result;
}
}
Str exportData(Db& db, bool onlyLinks) {
    JsonObject document;
    document.Insert(L"version", JsonValue::CreateNumberValue(1));
    auto list = [&](Kind kind) {
        JsonArray entries;
        for (auto& r : db.query("SELECT title,body,id FROM items WHERE kind=? ORDER BY title",
                                {to_wstring(int(kind))})) {
            JsonObject entry;
            entry.Insert(L"name", JsonValue::CreateStringValue(r[0]));
            entry.Insert(kind == Kind::Link ? L"link" : L"body", JsonValue::CreateStringValue(r[1]));
            if (!onlyLinks) entry.Insert(L"record", JsonValue::CreateStringValue(r[2]));
            entries.Append(entry);
        }
        return entries;
    };
    document.Insert(L"quicklinks", list(Kind::Link));
    if (!onlyLinks) {
        document.Insert(L"snippets", list(Kind::Snippet));
        document.Insert(L"format", JsonValue::CreateStringValue(L"Tinycast.Windows"));
        JsonObject values;
        for (auto& key : preferences) {
            Str v = db.get(key);
            if (!v.empty()) values.Insert(key, JsonValue::CreateStringValue(v));
        }
        document.Insert(L"preferences", values);
        JsonArray pins;
        for (auto& r :
             db.query("SELECT id,fav,hidden,alias FROM ranking WHERE (fav>0 OR hidden=1 OR alias<>'') "
                      "AND id NOT IN (SELECT id FROM items WHERE kind NOT IN (?,?)) ORDER BY fav LIMIT 2048",
                      {to_wstring(int(Kind::Link)), to_wstring(int(Kind::Snippet))})) {
            JsonObject entry;
            entry.Insert(L"id", JsonValue::CreateStringValue(r[0]));
            entry.Insert(L"favorite", JsonValue::CreateBooleanValue(integer(r[1]) > 0));
            entry.Insert(L"hidden", JsonValue::CreateBooleanValue(r[2] == L"1"));
            entry.Insert(L"alias", JsonValue::CreateStringValue(r[3]));
            pins.Append(entry);
        }
        document.Insert(L"launcher", pins);
    }
    return document.Stringify().c_str();
}
int importData(Db& db, const Str& text, bool onlyLinks) {
    if (!db.exec("BEGIN IMMEDIATE")) return -1;
    try {
        auto raw = JsonValue::Parse(text);
        JsonObject document;
        if (onlyLinks && raw.ValueType() == JsonValueType::Array)
            document.Insert(L"quicklinks", raw.GetArray());
        else {
            document = raw.GetObject();
            if (document.GetNamedNumber(L"version") != 1) throw 0;
        }
        int count = 0;
        Values remap;
        auto merge = [&](Kind kind, const JsonArray& array) {
            auto type = to_wstring(int(kind));
            std::set<Str> names, contents;
            for (auto& r : db.query("SELECT title,body FROM items WHERE kind=?", {type})) {
                names.insert(lower(trim(r[0])));
                contents.insert(r[1]);
            }
            for (auto const& value : array) {
                auto obj = value.GetObject();
                if (!obj.GetNamedBoolean(L"isEnabled", true)) continue;
                Str title = trim(obj.GetNamedString(L"name").c_str());
                Str body = obj.GetNamedString(kind == Kind::Link ? L"link" : L"body").c_str();
                if (title.empty() || title.size() > 256 || body.empty() || body.size() > 1048576) continue;
                Str record = obj.GetNamedString(L"record", L"").c_str();
                if (names.count(lower(title)) || contents.count(body)) {
                    if (!record.empty()) {
                        auto id = db.scalar("SELECT id FROM items WHERE kind=? AND title=? AND body=?",
                                            {type, title, body});
                        if (!id.empty()) remap[record] = id;
                    }
                    continue;
                }
                Str id = guid();
                if (!record.empty()) remap[record] = id;
                if (!db.exec("INSERT INTO items VALUES(?,?,?,?)", {id, type, title, body})) throw 0;
                if (!obj.GetNamedBoolean(L"showsInRootSearch", true))
                    if (!db.exec("INSERT INTO ranking(id,hidden) VALUES(?,1)", {id})) throw 0;
                names.insert(lower(title));
                contents.insert(body);
                ++count;
            }
        };
        merge(Kind::Link, document.GetNamedArray(L"quicklinks"));
        if (!onlyLinks) {
            if (document.GetNamedString(L"format") != L"Tinycast.Windows") throw 0;
            merge(Kind::Snippet, document.GetNamedArray(L"snippets"));
            auto values = document.GetNamedObject(L"preferences");
            for (auto& key : preferences)
                if (values.HasKey(key)) {
                    Str v = values.GetNamedString(key).c_str();
                    if (v.size() > (key == L"cards" ? 64u : 16u) || !db.set(key, v)) throw 0;
                }
            if (document.HasKey(L"launcher")) {
                int position = integer(db.scalar("SELECT max(fav) FROM ranking"));
                auto saved = document.GetNamedArray(L"launcher");
                if (saved.Size() > 2048) throw 0;
                for (auto value : saved) {
                    auto obj = value.GetObject();
                    Str id = obj.GetNamedString(L"id").c_str();
                    Str alias = obj.GetNamedString(L"alias", L"").c_str();
                    if (id.empty() || id.size() > 2048 || alias.size() > 256) continue;
                    if (remap.count(id)) id = remap[id];
                    if (!db.exec("INSERT INTO ranking(id,fav,hidden,alias) VALUES(?,?,?,?) ON CONFLICT(id) "
                                 "DO UPDATE SET "
                                 "fav=CASE WHEN fav=0 THEN excluded.fav ELSE fav "
                                 "END,hidden=max(hidden,excluded.hidden),"
                                 "alias=CASE WHEN alias='' THEN excluded.alias ELSE alias END",
                                 {id, obj.GetNamedBoolean(L"favorite", false) ? to_wstring(++position) : L"0",
                                  obj.GetNamedBoolean(L"hidden", false) ? L"1" : L"0", alias}))
                        throw 0;
                }
            }
        }
        if (!db.exec("COMMIT")) throw 0;
        return count;
    } catch (...) {
        db.exec("ROLLBACK");
        return -1;
    }
}
void AppCore::archive(bool saving, bool links) {
    modal = true;
    auto path = chooseFile(hwnd, saving, links);
    modal = false;
    SetForegroundWindow(hwnd);
    SetFocus(edit);
    if (path.empty()) return;
    if (saving) {
        auto data = exportData(db, links);
        bool ok = utf8(data).size() <= 16 * 1024 * 1024 && writeFile(path, data);
        report(ok ? L"Export saved" : L"Export failed or larger than 16 MiB");
    } else {
        confirm(links ? L"Merge these quicklinks? Only import trusted destinations."
                      : L"Import appearance, favorites, hidden items, aliases, snippets and quicklinks? Only "
                        L"import files "
                        L"you trust.",
                [this, path, links] {
                    int n = importData(db, readFile(path, 16 * 1024 * 1024), links);
                    if (n >= 0) refresh();
                    report(n < 0 ? L"Could not read this export" : L"Added " + to_wstring(n) + L" entries");
                });
    }
}
}
