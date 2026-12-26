#include "core.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
// Only presentation settings belong here. This file cannot authorize a feature.
const Values defaults{{L"accent", L"Blue"},
                      {L"transparency", L"0"},
                      {L"animations", L"0"},
                      {L"language", L"system"},
                      {L"joinLead", L"1"},
                      {L"theme", L"Dark"},
                      {L"size", L"100"},
                      {L"gap", L"0"},
                      {L"columns", L"9"},
                      {L"tone", L"0"},
                      {L"widgets", L"0"},
                      {L"compact", L"0"},
                      {L"cards", L"clock,battery,notes,clipboard"}};
Str snapshot(Db& db) {
    JsonObject obj;
    for (auto& [key, fallback] : defaults)
        obj.Insert(key, JsonValue::CreateStringValue(db.get(key, fallback)));
    return obj.Stringify().c_str();
}
bool valid(const Str& key, const Str& value) {
    int n = integer(value, -1);
    if (key == L"language") return languages().count(value) > 0;
    if (key == L"joinLead") return n >= 0 && n <= 10;
    if (key == L"accent")
        return value == L"Blue" || value == L"Mint" || value == L"Violet" || value == L"Amber" ||
               value == L"Rose";
    if (key == L"transparency") return n == 0 || n == 10 || n == 20 || n == 30;
    if (key == L"animations") return n == 0 || n == 1;
    if (key == L"theme") return value == L"Light" || value == L"Dark" || value == L"System";
    if (key == L"size") return n == 85 || n == 100 || n == 115;
    if (key == L"columns") return n >= 6 && n <= 10;
    if (key == L"tone") return n >= 0 && n <= 5;
    if (key == L"gap") return n >= 0 && n <= 64;
    if (key == L"widgets" || key == L"compact") return value == L"0" || value == L"1";
    if (key != L"cards") return false;
    if (value.empty()) return true;
    std::set<Str> seen;
    for (auto& id : split(value, L',')) {
        if (!seen.insert(id).second || seen.size() > 4 ||
            !std::any_of(gallery().begin(), gallery().end(), [&](auto& card) { return card.id == id; }))
            return false;
    }
    return true;
}
}
Str displaySettings(Db& db) { return snapshot(db); }
bool applyDisplay(Db& db, const Str& json) {
    Values values;
    for (auto pair : JsonObject::Parse(json)) {
        Str key = pair.Key().c_str(), value = pair.Value().GetString().c_str();
        if (!defaults.count(key) || !valid(key, value)) return false;
        values[key] = value;
    }
    if (values.size() != defaults.size() || !db.exec("BEGIN IMMEDIATE")) return false;
    for (auto& pair : values)
        if (!db.set(pair.first, pair.second)) {
            db.exec("ROLLBACK");
            return false;
        }
    if (db.exec("COMMIT")) return true;
    db.exec("ROLLBACK");
    return false;
}
void AppCore::mirrorChanged() {
    if (mirrorBusy || !enabled(L"settingsFile", false) || localPreferences.empty()) return;
    if (localPreferences != snapshot(db)) syncMirror();
}
void AppCore::syncMirror(bool initial) {
    if (!enabled(L"settingsFile", false)) {
        mirror.reset();
        mirrored.clear();
        localPreferences.clear();
        KillTimer(hwnd, timerMirror);
        mirrorPending = false;
        if (mirrorJob.valid()) mirrorJob.get();
        return;
    }
    if (mirrorJob.valid()) {
        mirrorPending = true;
        return;
    }
    auto dir = folder / L"Preferences";
    if (!mirror) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        auto watcher = std::make_unique<DirectoryWatch>();
        if (ec || !watcher->open(dir, hwnd, mirrorEvent)) {
            db.set(L"settingsFile", L"0");
            report(L"Could not watch settings.json");
            return;
        }
        mirror = std::move(watcher);
    }
    auto values = snapshot(db);
    if (initial) localPreferences = values;
    bool dirty = localPreferences != values;
    localPreferences = values;
    mirrorPending = false;
    mirrorJob = std::async(std::launch::async, [file = dir / L"settings.json", prior = mirrored, w = hwnd,
                                                values, dirty, initial] {
        std::error_code ec;
        bool present = fs::exists(file, ec);
        auto data = present ? readFile(file, 65536) : Str{};
        if (!ec &&
            ((!present && (dirty || initial)) || (present && dirty && data == prior && !prior.empty()))) {
            if (writeFile(file, values))
                data = values;
            else
                data.clear();
        }
        PostMessageW(w, mirrorReady, 0, 0);
        return data;
    });
}
void AppCore::finishMirror() {
    if (!mirrorJob.valid()) return;
    auto data = mirrorJob.get();
    if (!enabled(L"settingsFile", false)) return;
    if (!data.empty() && data != mirrored && data != localPreferences) {
        try {
            auto obj = JsonObject::Parse(data);
            Values changes;
            bool ignored = false;
            for (auto field : obj) {
                Str key = field.Key().c_str();
                if (field.Value().ValueType() != JsonValueType::String) {
                    ignored = true;
                    continue;
                }
                Str value = field.Value().GetString().c_str();
                if (!valid(key, value)) {
                    ignored = true;
                    continue;
                }
                if (!mirrorPending) changes[key] = value;
            }
            if (!mirrorPending) {
                if (db.exec("BEGIN IMMEDIATE")) {
                    bool ok = true;
                    for (auto& pair : changes) ok = ok && db.set(pair.first, pair.second);
                    if (!ok || !db.exec("COMMIT")) db.exec("ROLLBACK");
                }
                localPreferences = snapshot(db);
                mirrored = data;
                mirrorBusy = true;
                if (visible &&
                    (screen == Screen::Home || screen == Screen::Settings || screen == Screen::Widgets) &&
                    action < 0)
                    refresh();
                else {
                    readSettings();
                    resize();
                    draw();
                }
                mirrorBusy = false;
                if (ignored) report(L"Unsupported settings were ignored");
            }
        } catch (winrt::hresult_error const&) {
            report(L"Invalid settings.json. Current preferences kept.");
        }
    } else if (!data.empty())
        mirrored = data;
    if (mirrorPending) syncMirror();
}
}
