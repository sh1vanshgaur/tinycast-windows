#include "core.h"
namespace tc {
void AppCore::services(bool startup) {
    if (testing) return;
    if (enabled(L"extensions", false)) {
        if (!extensions.watch) scanExtensions();
    } else {
        stopExtension();
        extensions.commands.clear();
        extensions.watch.reset();
    }
    if (!enabled(L"ai") || !enabled(L"mcp", false)) {
        chatGrants.clear();
        stopProbe = true;
        if (reply && !reply->servers.empty()) cancelReply();
    }
    if (enabled(L"calendar")) {
        if (!meetings.empty()) SetTimer(hwnd, timerMeeting, 60000, nullptr);
        if (!armed) armed = time(nullptr);
    } else {
        KillTimer(hwnd, timerMeeting);
        calendarWatch.reset();
        armed = 0;
        meetings.clear();
        nextMeeting.clear();
    }
    if (startup && enabled(L"cloud", false)) syncCloud(true);
    if (enabled(L"updates", false)) {
        SetTimer(hwnd, timerUpdate, 12 * 3600000, nullptr);
        if (startup) checkUpdates(false);
    } else {
        KillTimer(hwnd, timerUpdate);
        if (!updates.staged.file.empty()) DeleteFileW(updates.staged.file.c_str());
        updates.staged = {};
        updates.status.clear();
    }
}
void AppCore::stopServices() {
    stopExtension();
    extensions.watch.reset();
    calendarWatch.reset();
    if (pendingTool) pendingTool->respond(false);
    stopProbe = true;
    cancelReply();
    disconnect();
    if (probe.valid()) probe.wait();
}
void AppCore::integrationSettings() {
    auto row = [&](Str id, Str title, Str section, Str detail, int icon, unsigned color) {
        source.emplace_back(Kind::Option, id, title, section, detail, section, icon, color);
    };
    auto state = [&](Str key) { return enabled(key, false) ? L"On" : L"Off"; };
    auto local = db.get(L"language", L"system");
    row(L"language", L"Language", L"General",
        languages().count(local) ? tr(languages().at(local)) : tr(L"System"), 0xe775, Theme::blue);
    row(L"manager", L"Manage Extensions", L"Extensions", L"Browse", 0xe74c, Theme::purple);
    row(L"extensions", L"Enable external extensions", L"Extensions", state(L"extensions"), 0xe74c, Theme::purple);
    row(L"extensionsDir", L"Open Extensions Folder", L"Extensions", L"Open", 0xe8b7, Theme::gold);
    row(L"rescan", L"Reload Extensions", L"Extensions", to_wstring(extensions.commands.size()) + L" commands",
        0xe72c, Theme::purple);
    row(L"mcp", L"Use MCP tools in Quick AI", L"MCP", state(L"mcp"), 0xe945, Theme::blue);
    row(L"toolRounds", L"Tool call rounds", L"MCP", db.get(L"toolRounds", L"25"), 0xe8ef, Theme::blue);
    row(L"servers", L"MCP Servers", L"MCP", L"Manage", 0xe90f, Theme::blue);
    row(L"calendarURL", L"Calendar subscription", L"Calendar",
        db.get(L"calendarURL").empty() ? L"Configure" : L"Connected", 0xe774, Theme::red);
    row(L"outlook", L"Read classic Outlook calendar", L"Calendar", state(L"outlook"), 0xe787, Theme::red);
    row(L"autoJoin", L"Auto-join meetings", L"Calendar", state(L"autoJoin"), 0xe714, Theme::red);
    row(L"joinLead", L"Join before start", L"Calendar", db.get(L"joinLead", L"1") + L" min", 0xe823,
        Theme::red);
    row(L"cloud", L"Cloud Sync", L"Cloud Sync", state(L"cloud"), 0xe753, Theme::teal);
    row(L"cloudFolder", L"OneDrive or synced folder", L"Cloud Sync", db.get(L"cloudFolder", L"Choose"),
        0xe8b7, Theme::teal);
    row(L"sync", L"Sync Now", L"Cloud Sync", cloud.status, 0xe895, Theme::teal);
    row(L"feed", L"Windows update feed", L"Updates", db.get(L"feed", L"Configure"), 0xe774, Theme::green);
    row(L"updates", L"Automatic updates", L"Updates", state(L"updates"), 0xe895, Theme::green);
    row(L"check", L"Check for Updates", L"Updates", updates.status, 0xe72c, Theme::green);
}
bool AppCore::integrationCommand(const Str& id) {
    if (id == L"manage-mcp")
        navigate(Screen::Servers);
    else if (id == L"manage-extensions")
        navigate(Screen::ExtensionManager);
    else if (id == L"sync-now")
        syncCloud();
    else if (id == L"check-updates")
        checkUpdates(true);
    else
        return false;
    return true;
}
bool AppCore::integrationPreference(const Item& item) {
    Str id = item.id;
    if (screen == Screen::Servers) {
        serverAction(id);
        return true;
    }
    if (screen == Screen::Languages) {
        db.set(L"language", id);
        back();
        refresh();
        return true;
    }
    if (screen != Screen::Settings && screen != Screen::ExtensionManager) return false;
    if (id == L"manager")
        navigate(Screen::ExtensionManager);
    else if (screen == Screen::ExtensionManager && (id.rfind(L"pack:", 0) == 0 || id.rfind(L"bundle:", 0) == 0)) {
        db.set(id, item.detail == L"On" ? L"0" : L"1");
        refresh();
    } else if (id == L"servers")
        navigate(Screen::Servers);
    else if (id == L"toolRounds") {
        dialog(L"Maximum tool rounds per response", {}, [this, id](Str rounds) {
            db.set(id, rounds);
            refresh();
        });
        options = {L"10", L"25", L"50", L"100"};
        selectOption(1);
    } else if (id == L"language")
        navigate(Screen::Languages);
    else if (id == L"rescan")
        scanExtensions();
    else if (id == L"extensionsDir") {
        std::error_code ec;
        auto dir = folder / L"Extensions";
        fs::create_directories(dir, ec);
        if (ec || (!desktopTest && !testing && !launch(dir.wstring())))
            report(L"Cannot open the Extensions folder");
    } else if (id == L"calendarURL") {
        dialog(
            L"Private HTTPS calendar URL. Leave blank to disconnect.", db.get(id),
            [this, id](Str url) {
                if (!url.empty() && !validEndpoint(url)) {
                    report(L"Invalid calendar address");
                    return;
                }
                db.set(id, url);
                readAgenda();
                refresh();
            },
            false, true);
    } else if (id == L"joinLead") {
        dialog(L"Minutes before the meeting", {}, [this, id](Str s) {
            db.set(id, s);
            refresh();
        });
        options = {L"0", L"1", L"2", L"5", L"10"};
        selectOption(1);
    } else if (id == L"cloudFolder" || (id == L"cloud" && db.get(L"cloudFolder").empty())) {
        wchar_t value[MAX_PATH]{};
        if (!desktopTest && !testing && GetEnvironmentVariableW(L"OneDrive", value, MAX_PATH) >= MAX_PATH)
            value[0] = 0;
        dialog(L"Existing local OneDrive or sync folder. Tinycast creates a Tinycast Sync subfolder.",
               db.get(L"cloudFolder", value), [this](Str name) {
                   fs::path p = trim(name);
                   std::error_code ec;
                   if (!p.is_absolute() || !fs::is_directory(p, ec) ||
                       lower(p.lexically_normal().wstring()).rfind(lower(folder.wstring()), 0) == 0) {
                       report(L"Choose an existing folder outside the Tinycast profile");
                       return;
                   }
                   confirm(L"Sync notes, snippets, web quicklinks and appearance with this folder? Anyone "
                           L"with access can read and edit them.\n" +
                               p.wstring(),
                           [this, p] {
                               disconnect();
                               db.set(L"cloudFolder", p.wstring());
                               db.set(L"cloud", L"1");
                               syncCloud(true);
                               refresh();
                           });
               });
    } else if (id == L"sync")
        syncCloud();
    else if (id == L"check")
        checkUpdates(true);
    else if (id == L"feed") {
        dialog(L"Signed Windows release feed URL. Leave blank to remove.", db.get(id), [this, id](Str url) {
            if (url.empty()) {
                db.set(L"updates", L"0");
                db.set(id, {});
                db.set(L"updateKey", {});
                services();
                refresh();
                return;
            }
            if (!validEndpoint(url)) {
                report(L"Choose an HTTPS release feed");
                return;
            }
            dialog(L"Trusted publisher's public key file (.pub)", {}, [this, url, id](Str path) {
                auto key = trim(readFile(path, 4096));
                if (!validUpdateKey(key)) {
                    report(L"Invalid publisher key");
                    return;
                }
                confirm(L"Trust this key to install Windows releases from " + url + L" on exit?\n" + path,
                        [this, url, id, key] {
                            if (!updates.staged.file.empty()) DeleteFileW(updates.staged.file.c_str());
                            updates.staged = {};
                            db.set(id, url);
                            db.set(L"updateKey", key);
                            db.set(L"updates", L"1");
                            services();
                            refresh();
                            checkUpdates(true);
                        });
            });
        });
    } else if (id == L"extensions" || id == L"mcp" || id == L"autoJoin" || id == L"outlook" ||
               id == L"cloud" || id == L"updates") {
        bool turnOn = !enabled(id, false);
        if (id == L"updates" && db.get(L"feed").empty()) {
            navigate(Screen::Settings, L"Windows update feed");
            return true;
        }
        auto toggle = [this, id, turnOn] {
            db.set(id, turnOn ? L"1" : L"0");
            if (id == L"cloud") {
                if (turnOn)
                    syncCloud(true);
                else
                    disconnect();
            }
            if (id == L"autoJoin") {
                armed = time(nullptr);
                calendarTick(armed);
            }
            services();
            if (id == L"outlook") readAgenda();
            refresh();
        };
        if (turnOn && id == L"autoJoin")
            confirm(L"Open recognized meeting links automatically, including invitations from other people?",
                    toggle);
        else if (turnOn && id == L"outlook")
            confirm(L"Read appointments from the default calendar in running classic Outlook?", toggle);
        else if (turnOn && id == L"mcp")
            confirm(L"Start enabled servers during Quick AI requests and share tool descriptions with the AI "
                    L"provider? Calls require approval.",
                    toggle);
        else if (turnOn && id == L"cloud")
            confirm(L"Resume syncing notes, snippets, web quicklinks and appearance?", toggle);
        else
            toggle();
    } else
        return false;
    return true;
}
bool AppCore::serviceEvent(UINT msg, WPARAM param) {
    if (msg == WM_TIMER) {
        if (param == timerMeeting) {
            calendarTick(time(nullptr));
            if (visible && action < 0 && screen == Screen::Home && query.empty()) {
                auto id = current() ? current()->id : Str{};
                filter();
                auto match = std::find_if(rows.begin(), rows.end(), [&](auto& r) { return r.item.id == id; });
                if (match != rows.end()) select(int(match - rows.begin()));
                draw();
            }
            return true;
        }
        if (param == timerUpdate) {
            checkUpdates(false);
            return true;
        }
        if (param > timerExtSearch) return false;
        KillTimer(hwnd, param);
        if (param == timerExt) scanExtensions();
        if (param == timerExtSearch) extensionSearch();
        if (param == timerSync) syncCloud();
        if (param == timerCalendarReload && calendarWatch) readAgenda();
    } else if (msg == extScanEvent && extensions.scan.valid()) {
        auto result = extensions.scan.get();
        if (enabled(L"extensions", false)) {
            extensions.commands.clear();
            for (auto& entry : result) extensions.commands.emplace(entry.id, entry);
            buildCatalog();
            if (visible && action < 0 && (screen == Screen::Home || screen == Screen::Settings ||
                                          screen == Screen::ExtensionManager)) {
                loadSource();
                filter();
                resize();
                draw();
            }
            if (extensions.pending) scanExtensions();
        }
    } else if (msg == extWatchEvent)
        SetTimer(hwnd, timerExt, 500, nullptr);
    else if (msg == extFrameEvent)
        extensionFrame();
    else if (msg == toolEvent)
        toolRequest();
    else if (msg == probeEvent && probe.valid()) {
        auto result = probe.get();
        if (visible && !stopProbe) report(result);
    } else if (msg == cloudReadyEvent)
        finishSync();
    else if (msg == cloudWatchEvent)
        queueSync();
    else if (msg == updateEvent)
        finishUpdate();
    else if (msg == calendarWatchEvent && calendarWatch)
        SetTimer(hwnd, timerCalendarReload, 500, nullptr);
    return true;
}
}
