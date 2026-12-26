#include "core.h"
#include <shlwapi.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
Str field(const JsonObject& obj, const wchar_t* key) { return obj.GetNamedString(key, L"").c_str(); }
void put(JsonObject& obj, const wchar_t* key, const Str& value) {
    obj.Insert(key, JsonValue::CreateStringValue(value));
}
bool simpleName(const Str& s) {
    return !s.empty() && s.size() <= 80 && s.front() != L'.' && s.back() != L'.' &&
           s.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._") ==
               Str::npos;
}
bool direct(const fs::path& p) { return !(GetFileAttributesW(p.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT); }
void discover(const fs::path& dir, std::vector<ExtensionCommand>& result) {
    std::error_code ec;
    size_t seen = 0;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        auto path = it->path();
        if (result.size() >= 256 || ++seen > 512) break;
        if (path.extension() != L".tcext" || !direct(path)) continue;
        auto contents = path / L"Contents", resources = contents / L"Resources",
             windows = contents / L"Windows";
        if (!direct(contents) || !direct(resources) || !direct(resources / L"extension.json"))
            continue;
        try {
            auto manifest = JsonObject::Parse(readFile(resources / L"extension.json", 131072));
            auto id = field(manifest, L"id");
            bool search = field(manifest, L"type") == L"search";
            auto exe = windows / (id + L".exe");
            if (!simpleName(id) || id != path.stem().wstring() || field(manifest, L"api") != L"1.0" ||
                (!search && (!direct(windows) || !direct(exe) || !fs::is_regular_file(exe, ec))))
                continue;
            for (auto cmd : manifest.GetNamedArray(L"commands")) {
                if (result.size() >= 256) break;
                auto obj = cmd.GetObject();
                auto name = field(obj, L"name"), title = field(obj, L"title");
                if (!simpleName(name) || title.empty() || title.size() > 128) continue;
                Str url;
                if (search) {
                    url = field(obj, L"url");
                    auto slot = url.find(L"{query}");
                    auto slash = url.find(L'/', 8);
                    if (url.rfind(L"https://", 0) != 0 || slash == Str::npos || slot == Str::npos ||
                        slot <= slash || url.find(L"{query}", slot + 7) != Str::npos ||
                        !validEndpoint(replace(url, L"{query}", L"x"))) continue;
                }
                if (manifest.HasKey(L"preferences"))
                    obj.Insert(L"shared", manifest.GetNamedArray(L"preferences"));
                Str data = obj.Stringify().c_str();
                if (data.size() <= 16384)
                    result.push_back({L"ext:" + id + L":" + name, field(manifest, L"name").substr(0, 100),
                                      title, name, data, search ? fs::path{} : exe, url});
            }
        } catch (winrt::hresult_error const&) {
        }
    }
}
void process(ExtensionSession& session, HWND window, const fs::path& exe, bool fixtureMode,
             const Str& start) {
    Child child;
    auto receive = [&](Str message) {
        std::lock_guard<std::mutex> guard(session.mutex);
        if (session.output.size() >= 4) return false;
        session.output.push_back(std::move(message));
        PostMessageW(window, extFrameEvent, 0, 0);
        return true;
    };
    if (!child.start(exe, fixtureMode ? L"--test-service extension" : L"") || !child.send(start, true)) {
        receive({});
        return;
    }
    while (!session.stopped) {
        Str message;
        {
            std::lock_guard<std::mutex> guard(session.mutex);
            if (!session.input.empty()) {
                message = std::move(session.input.front());
                session.input.pop_front();
            }
        }
        if (!message.empty() && !child.send(message, true)) break;
        auto response = child.receive(true, session.stopped, 60);
        if (!response.empty()) {
            if (!receive(std::move(response))) break;
        } else {
            DWORD length = 0, ready = 0;
            if (child.pending.size() >= 4) {
                memcpy(&length, child.pending.data(), 4);
                if (!length || length > 2097152) break;
            }
            if (WaitForSingleObject(child.process.h, 0) != WAIT_TIMEOUT ||
                !PeekNamedPipe(child.output.h, nullptr, 0, nullptr, &ready, nullptr))
                break;
        }
    }
    if (session.stopped)
        child.send(LR"({"type":"stop","reason":"closed"})", true);
    else
        receive({});
}
void sendEvent(Extensions& ext, JsonObject input) {
    if (!ext.live) return;
    JsonObject msg;
    put(msg, L"type", L"event");
    if (!ext.screenToken.empty()) put(msg, L"screenToken", ext.screenToken);
    auto token = guid();
    if (token.size() == 38) token = token.substr(1, 36);
    put(msg, L"actionToken", token);
    msg.Insert(L"revision", JsonValue::CreateNumberValue(ext.revision));
    msg.Insert(L"input", input);
    ext.live->send(msg.Stringify().c_str());
}
}
void AppCore::scanExtensions() {
    if (testing || !enabled(L"extensions", false)) return;
    if (extensions.scan.valid()) {
        extensions.pending = true;
        return;
    }
    auto dir = folder / L"Extensions";
    std::error_code ec;
    fs::create_directories(dir, ec);
    extensions.pending = false;
    extensions.watch = std::make_unique<DirectoryWatch>();
    extensions.watch->open(dir, hwnd, extWatchEvent);
    extensions.scan = std::async(std::launch::async, [dir, w = hwnd] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::vector<ExtensionCommand> commands;
        discover(dir, commands);
        CoUninitialize();
        PostMessageW(w, extScanEvent, 0, 0);
        return commands;
    });
}
void ExtensionSession::send(Str data) {
    std::lock_guard<std::mutex> guard(mutex);
    if (input.size() < 32) input.push_back(std::move(data));
}
void ExtensionSession::stop() {
    stopped = true;
    if (worker.valid()) worker.wait();
}
ExtensionSession::~ExtensionSession() { stop(); }
void AppCore::stopExtension() {
    KillTimer(hwnd, timerExtSearch);
    extensions.live.reset();
    extensions.title.clear();
    Items().swap(extensions.items);
    extensions.actions.clear();
    extensions.form.clear();
    extensions.grid = 0;
    extensions.ids.clear();
    extensions.selection.clear();
    extensions.revision = -1;
    extensions.screenToken.clear();
    extensions.pendingReply.clear();
    extensions.remoteSearch = false;
}
void AppCore::enterExtension(const Str& id, Values args, size_t index) {
    if (!available(id)) return;
    ExtensionCommand cmd;
    if (id == L"builtin:colors") {
        cmd = {id, L"Palette Colors", L"Browse Palette Colors", L"browse", L"{}",
               executable().parent_path() / L"Examples" / L"colors.tcext" / L"Contents" / L"Windows" /
                   L"colors.exe"};
    } else {
        if (!enabled(L"extensions", false) || !extensions.commands.count(id)) return;
        cmd = extensions.commands.at(id);
    }
    if (!cmd.searchUrl.empty()) {
        dialog(cmd.title, L"", [this, cmd](Str term) {
            term = trim(term);
            auto url = replace(cmd.searchUrl, L"{query}", encode(term));
            if (term.empty() || !validEndpoint(url)) {
                report(L"Enter a shorter, non-empty search");
                return;
            }
            confirm(L"Open this extension search in your browser?\n" + url, [this, cmd, url] {
                auto it = extensions.commands.find(cmd.id);
                if (it == extensions.commands.end() || it->second.searchUrl != cmd.searchUrl ||
                    !available(cmd.id)) return;
                hide();
                if (desktopTest) pendingQuery = url;
                else if (!launch(url)) report(L"Could not open the search");
            });
        });
        return;
    }
    if (!index) {
        confirm(L"Run this extension with full access as your Windows user?\n" + cmd.exe.wstring(),
                [this, id, cmd] {
                    if (id == L"builtin:colors" ||
                        (extensions.commands.count(id) && extensions.commands.at(id).exe == cmd.exe))
                        enterExtension(id, {}, 1);
                });
        return;
    }
    try {
        auto obj = JsonObject::Parse(cmd.manifest);
        size_t currentIndex = 0;
        JsonObject params, prefs, commandPrefs;
        for (auto key : {L"shared", L"preferences", L"arguments"}) {
            if (!obj.HasKey(key)) continue;
            for (auto item : obj.GetNamedArray(key)) {
                if (++currentIndex > 24) throw winrt::hresult_invalid_argument();
                auto def = item.GetObject();
                Str name = field(def, L"name"), type = field(def, L"type"), label = field(def, L"title");
                if (!simpleName(name)) throw winrt::hresult_invalid_argument();
                if (currentIndex == index) {
                    bool required = def.GetNamedBoolean(L"required", false);
                    bool secret = type == L"secure" || type == L"password";
                    Str initial = secret ? L"" : field(def, L"default");
                    dialog(
                        cmd.title + L" • " + (label.empty() ? name : label), initial,
                        [this, id, args, index, required](Str value) mutable {
                            if (required && trim(value).empty()) {
                                report(L"This field is required");
                                return;
                            }
                            args[to_wstring(index)] = value;
                            enterExtension(id, std::move(args), index + 1);
                        },
                        false, secret);
                    if (type == L"choice" && def.HasKey(L"options")) {
                        for (auto value : def.GetNamedArray(L"options"))
                            if (options.size() < 64) options.push_back(value.GetString().c_str());
                        if (!options.empty()) selectOption(1);
                    }
                    return;
                }
                auto& dictionaryObject = Str(key) == L"shared"        ? prefs
                                         : Str(key) == L"preferences" ? commandPrefs
                                                                      : params;
                put(dictionaryObject, name.c_str(), args[to_wstring(currentIndex)]);
            }
        }
        fs::path data = folder / L"ExtensionData" / cmd.exe.stem();
        std::error_code ec;
        fs::create_directories(data, ec);
        wchar_t url[4096]{};
        DWORD size = 4096;
        if (ec || FAILED(UrlCreateFromPathW(data.c_str(), url, &size, 0))) {
            report(L"Cannot open extension data");
            return;
        }
        JsonObject start;
        put(start, L"type", L"start");
        put(start, L"api", L"1.0");
        put(start, L"command", cmd.command);
        put(start, L"reason", L"user");
        put(start, L"dataFolder", Str(url) + L"/");
        put(start, L"locale", language.code);
        put(start, L"appearance", light ? L"light" : L"dark");
        start.Insert(L"arguments", params);
        start.Insert(L"commandPreferences", commandPrefs);
        start.Insert(L"preferences", prefs);
        stopExtension();
        extensions.title = cmd.title;
        extensions.live = std::make_unique<ExtensionSession>();
        navigate(Screen::Extension);
        auto& session = *extensions.live;
        session.worker =
            std::async(std::launch::async, process, std::ref(session), hwnd, cmd.exe,
                       desktopTest && cmd.exe.stem() == L"inspector", Str(start.Stringify().c_str()));
    } catch (winrt::hresult_error const&) {
        report(L"Invalid extension command");
    }
}
void AppCore::extensionSelect() {
    if (screen != Screen::Extension || !extensions.live || !current() || !extensions.ids.count(current()->id))
        return;
    auto key = extensions.ids.at(current()->id);
    if (extensions.selection == key) return;
    extensions.selection = key;
    JsonObject input;
    put(input, L"type", L"select");
    put(input, L"item", key);
    sendEvent(extensions, input);
}
void AppCore::extensionSearch() {
    if (screen != Screen::Extension || !extensions.remoteSearch) return;
    JsonObject input;
    put(input, L"type", L"search");
    put(input, L"text", query);
    sendEvent(extensions, input);
}
void AppCore::extensionAction(const Str& id) {
    if (!extensions.live || screen != Screen::Extension) return;
    if (extensions.form.count(id)) {
        auto spec = extensions.form[id];
        auto item = JsonObject::Parse(spec);
        auto type = field(item, L"type");
        if (type == L"checkbox") {
            item.Insert(L"value", JsonValue::CreateBooleanValue(!item.GetNamedBoolean(L"value", false)));
            extensions.form[id] = item.Stringify().c_str();
            for (auto& row : extensions.items)
                if (row.id == id) row.value = item.GetNamedBoolean(L"value") ? L"On" : L"Off";
            previewId.clear();
            filter();
            draw();
            return;
        }
        auto rev = extensions.revision;
        bool secret = type == L"secure" || type == L"password";
        dialog(
            field(item, L"title"), field(item, L"value"),
            [this, id, spec, rev, secret](Str value) {
                if (!extensions.live || rev != extensions.revision) return;
                auto def = JsonObject::Parse(spec);
                if (def.HasKey(L"options"))
                    for (auto option : def.GetNamedArray(L"options")) {
                        auto choiceObj = option.GetObject();
                        if (field(choiceObj, L"title") == value) {
                            value = field(choiceObj, L"value");
                            break;
                        }
                    }
                put(def, L"value", value);
                extensions.form[id] = def.Stringify().c_str();
                for (auto& row : extensions.items)
                    if (row.id == id) row.value = secret ? L"••••" : value;
                previewId.clear();
                filter();
                draw();
            },
            false, secret);
        if (item.HasKey(L"options")) {
            for (auto val : item.GetNamedArray(L"options"))
                options.push_back(field(val.GetObject(), L"title"));
            if (!options.empty()) selectOption(1);
        }
        return;
    }
    auto invoke = [this, rev = extensions.revision](Str name) {
        if (!extensions.live || rev != extensions.revision) return;
        JsonObject input;
        put(input, L"action", name);
        put(input, L"type", extensions.form.empty() ? L"action" : L"submit");
        if (!extensions.form.empty()) {
            JsonObject values;
            for (auto& pair : extensions.form) {
                auto obj = JsonObject::Parse(pair.second);
                values.Insert(field(obj, L"id"),
                              obj.GetNamedValue(L"value", JsonValue::CreateStringValue(L"")));
            }
            input.Insert(L"values", values);
        }
        sendEvent(extensions, input);
    };
    auto list = extensions.actions[id];
    if (list.empty()) {
        report(L"No actions available");
        return;
    }
    if (list.size() == 1) {
        invoke(list[0][0]);
        return;
    }
    dialog(L"Choose an action", {}, [invoke, list](Str value) {
        for (auto& row : list)
            if (row[1] == value) {
                invoke(row[0]);
                break;
            }
    });
    for (auto& row : list) options.push_back(row[1]);
    selectOption(1);
}
void AppCore::extensionFrame() {
    auto& ext = extensions;
    if (!ext.live || screen != Screen::Extension || action >= 0) return;
    for (;;) {
        Str raw;
        {
            std::lock_guard<std::mutex> guard(ext.live->mutex);
            if (ext.live->output.empty()) return;
            raw = std::move(ext.live->output.front());
            ext.live->output.pop_front();
        }
        if (raw.empty()) {
            back();
            report(L"Extension closed");
            return;
        }
        try {
            auto obj = JsonObject::Parse(raw);
            auto type = field(obj, L"type");
            if (type == L"request") {
                auto call = obj.GetNamedObject(L"call");
                auto op = field(call, L"type");
                Str response = L"{\"type\":\"reply\",\"id\":" + to_wstring(int(obj.GetNamedNumber(L"id")));
                Str reject = response + LR"(,"error":{"type":"permission-off"}})";
                if (op == L"hud" || op == L"show-toast") {
                    auto message = op == L"hud" ? field(call, L"text")
                                                : field(call.GetNamedObject(L"toast"), L"message");
                    report(ext.title + L" • " + message.substr(0, 160));
                    ext.live->send(response + L"}");
                    continue;
                }
                if (op == L"close-palette") {
                    hide();
                    return;
                }
                if (op == L"open-settings") {
                    navigate(Screen::Settings, L"extensions");
                    return;
                }
                Str question, text = field(call, L"text");
                if (op == L"confirm") question = field(call, L"title") + L"\n" + field(call, L"message");
                if (op == L"copy" || op == L"paste") {
                    if (text.size() > 8192) {
                        ext.live->send(reject);
                        continue;
                    }
                    question =
                        (op == L"copy" ? L"Copy to clipboard?\n" : L"Paste into the active application?\n") +
                        text;
                }
                if (op == L"open") {
                    text = field(call, L"url");
                    if (validEndpoint(text) && lower(text).rfind(L"https://", 0) == 0)
                        question = L"Open this link?\n" + text;
                }
                if (op == L"read-clipboard")
                    question = L"Allow this extension to read your clipboard text once?";
                if (!question.empty()) {
                    ext.pendingReply = op == L"confirm" ? response + LR"(,"confirmed":false})" : reject;
                    confirm(ext.title + L" • " + question, [this, response, text, op, reject] {
                        if (!extensions.live) return;
                        if (op == L"confirm")
                            extensions.live->send(response + LR"(,"confirmed":true})");
                        else if (op == L"read-clipboard") {
                            auto data = readClipboard();
                            if (data.size() > 131072) {
                                extensions.live->send(reject);
                                return;
                            }
                            auto doc = JsonObject::Parse(response + L"}");
                            put(doc, L"text", data);
                            extensions.live->send(doc.Stringify().c_str());
                        } else if (op == L"open") {
                            if (desktopTest) pendingQuery = text;
                            extensions.live->send(desktopTest || (!testing && launch(text)) ? response + L"}"
                                                                                            : reject);
                        } else {
                            bool ok = writeClipboard(text);
                            extensions.live->send(ok ? response + L"}" : reject);
                            if (ok && op == L"paste") paste();
                        }
                    });
                    return;
                }
                ext.live->send(reject);
                continue;
            }
            if (type == L"toast") {
                report(field(obj, L"message"));
                continue;
            }
            if (type != L"render") continue;
            auto rev = obj.GetNamedNumber(L"revision");
            if (rev <= ext.revision || rev > INT_MAX) continue;
            auto ui = obj.GetNamedObject(L"ui");
            auto view = field(ui, L"type");
            ext.items.clear();
            ext.actions.clear();
            ext.form.clear();
            ext.ids.clear();
            ext.grid = view == L"grid"
                           ? std::clamp(int(std::clamp(ui.GetNamedNumber(L"columns", 4), 2., 8.)), 2, 8)
                           : 0;
            ext.revision = int(rev);
            ext.screenToken = field(obj, L"screenToken");
            if (view == L"form" || view == L"detail") setQuery(L"");
            ext.remoteSearch = ui.GetNamedBoolean(L"handlesSearch", false);
            auto row = [&](JsonObject spec, Str title, Str text, Str detail, bool form = false) {
                if (ext.items.size() >= 1024) return;
                Str id = to_wstring(ext.items.size());
                if (!form && spec.HasKey(L"id")) ext.ids[id] = field(spec, L"id");
                if (form) ext.form[id] = spec.Stringify().c_str();
                if (spec.HasKey(L"actions"))
                    for (auto act : spec.GetNamedArray(L"actions")) {
                        auto a = act.GetObject();
                        if (ext.actions[id].size() < 32)
                            ext.actions[id].push_back({field(a, L"id"), field(a, L"title")});
                    }
                ext.items.emplace_back(Kind::ExtensionRow, id, title.substr(0, 256), text.substr(0, 8192),
                                       detail.substr(0, 256), detail, form ? 0xe70f : 0xe74c, Theme::purple);
            };
            if (view == L"detail")
                row(ui, ext.title, field(ui, L"markdown"), L"Detail");
            else if (view == L"list" || view == L"grid") {
                for (auto group : ui.GetNamedArray(L"sections"))
                    for (auto val : group.GetObject().GetNamedArray(L"items")) {
                        auto entry = val.GetObject();
                        auto title = field(entry, L"title"), subtitle = field(entry, L"subtitle");
                        auto text = title + L"\n\n" + subtitle;
                        if (entry.HasKey(L"detail"))
                            text = field(entry.GetNamedObject(L"detail"), L"markdown");
                        row(entry, title, text, subtitle);
                    }
            } else if (view == L"form") {
                for (auto val : ui.GetNamedArray(L"fields")) {
                    auto entry = val.GetObject();
                    auto kind = field(entry, L"type");
                    Str value = kind == L"checkbox"
                                    ? (entry.GetNamedBoolean(L"value", false) ? L"On" : L"Off")
                                : kind == L"secure" || kind == L"password" ? L"••••"
                                                                           : field(entry, L"value");
                    if (entry.HasKey(L"options"))
                        for (auto option : entry.GetNamedArray(L"options")) (void)option.GetObject();
                    row(entry, field(entry, L"title"), value, kind, true);
                }
                row(ui, L"Submit", ext.title, L"Form");
            } else {
                report(L"Unsupported extension view");
                continue;
            }
            previewId.clear();
            filter();
            resize();
            draw();
        } catch (winrt::hresult_error const&) {
            report(L"Invalid extension response");
        }
    }
}
}
