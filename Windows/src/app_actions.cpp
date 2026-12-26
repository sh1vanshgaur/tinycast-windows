#include "core.h"
#include <appmodel.h>
#include <tlhelp32.h>

namespace tc {
namespace {
bool sharedHost(const Str& path) {
    auto file = lower(fs::path(path).filename().wstring());
    return file == L"explorer.exe" || file == L"applicationframehost.exe" || file == L"rundll32.exe" ||
           file == L"dllhost.exe" || file == L"control.exe" || file == L"cmd.exe" ||
           file == L"powershell.exe" || file == L"wscript.exe";
}
bool systemBackgroundProcess(const Str& path) {
    static const Str windowsDir = [] {
        wchar_t dir[MAX_PATH]{};
        auto len = GetSystemWindowsDirectoryW(dir, MAX_PATH);
        return len && len < MAX_PATH ? lower(dir) + L"\\" : Str{};
    }();
    return windowsDir.empty() || lower(path).rfind(windowsDir, 0) == 0;
}
std::optional<QuitTarget> inspectApplication(HANDLE process, HWND window) {
    if (!process || WaitForSingleObject(process, 0) != WAIT_TIMEOUT) return {};
    DWORD pid = GetProcessId(process), session = 0, current = 0, ownerPid = 0;
    if (!pid || pid == GetCurrentProcessId() || !ProcessIdToSessionId(pid, &session) ||
        !ProcessIdToSessionId(GetCurrentProcessId(), &current) || session != current) return {};
    if (window && (!IsWindowVisible(window) || window == GetShellWindow() ||
                   !GetWindowThreadProcessId(window, &ownerPid) || ownerPid != pid)) return {};
    auto path = processImagePath(process);
    if (path.empty() || sharedHost(path) || (!window && systemBackgroundProcess(path))) return {};
    BOOL critical = TRUE;
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!IsProcessCritical(process, &critical) || critical ||
        !GetProcessTimes(process, &created, &exited, &kernel, &user)) return {};
    struct User {
        TOKEN_USER account;
        BYTE storage[SECURITY_MAX_SID_SIZE];
    } owner{}, self{};
    Handle token;
    DWORD bytes = 0;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token.h) ||
        !GetTokenInformation(token.h, TokenUser, &owner, sizeof owner, &bytes) ||
        !GetTokenInformation(GetCurrentProcessToken(), TokenUser, &self, sizeof self, &bytes) ||
        !EqualSid(owner.account.User.Sid, self.account.User.Sid)) return {};
    return QuitTarget{{window, pid, std::move(path)}, created};
}
bool sameAppId(DWORD pid, const Str& expected) {
    if (expected.empty()) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t id[256]{};
    UINT32 size = 256;
    auto status = GetApplicationUserModelId(process, &size, id);
    CloseHandle(process);
    return status == ERROR_SUCCESS && expected == id;
}
}

bool Item::canElevate() const {
    if (kind != Kind::App) return false;
    if (identity && !identity->path.empty()) return true;
    if (value.size() < 4 || value[1] != L':') return false;
    auto ext = lower(fs::path(value).extension().wstring());
    return ext == L".exe" || ext == L".lnk";
}

bool AppWindow::valid() const {
    DWORD owner = 0;
    return IsWindow(window) && GetWindowThreadProcessId(window, &owner) && pid == owner && !path.empty() &&
           processPath(window) == path;
}

void AppCore::loadQuitTargets() {
    if (!available(L"force-quit") || testing) return;
    auto add = [&](const Str& key, const Str& path, const Str& title, bool hung) {
        auto file = fs::path(path);
        auto folded = lower(path);
        auto app = std::find_if(installed.begin(), installed.end(), [&](const Item& item) {
            return item.identity && item.identity->path == folded;
        });
        auto name = app == installed.end() ? file.stem().wstring() : app->title;
        source.emplace_back(Kind::RunningApp, key, name, path, title,
                            file.filename().wstring() + L" " + key + L" " + title, 0xe8bb,
                            hung ? Theme::red : 0);
    };
    for (const auto& win : windows()) {
        HWND w = reinterpret_cast<HWND>(_wcstoui64(win.id.c_str(), nullptr, 10));
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(w, &pid) || !pid || win.value.empty() ||
            (desktopTest && !testQuitPids.count(pid))) continue;
        auto key = to_wstring(pid);
        bool hung = IsHungAppWindow(w) != FALSE;
        auto other = std::find_if(source.begin(), source.end(), [&](const Item& row) { return row.id == key; });
        if (other != source.end()) {
            other->terms += L" " + win.name;
            if (hung) other->tint = Theme::red;
            continue;
        }
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
        auto entry = inspectApplication(process.h, w);
        if (!entry || entry->app.path != win.value) continue;
        quitTargets.emplace(key, std::move(*entry));
        add(key, win.value, win.title, hung);
    }
    std::stable_sort(source.begin(), source.end(), [](const Item& a, const Item& b) {
        return a.tint != b.tint ? a.tint == Theme::red : a.name < b.name;
    });

    // Tray apps and windowless processes don't appear in the window switcher.
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.h == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W info{};
    info.dwSize = sizeof info;
    std::map<Str, Str> parents;
    for (BOOL ok = Process32FirstW(snapshot.h, &info); ok; ok = Process32NextW(snapshot.h, &info)) {
        auto pid = info.th32ProcessID;
        if (!pid || pid == GetCurrentProcessId() || (desktopTest && !testQuitPids.count(pid))) continue;
        auto key = to_wstring(pid);
        if (quitTargets.count(key)) continue;
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
        auto entry = inspectApplication(process.h, nullptr);
        if (!entry) continue;
        quitTargets.emplace(key, std::move(*entry));
        parents.emplace(key, to_wstring(info.th32ParentProcessID));
    }
    auto first = source.size();
    for (auto& [key, parentId] : parents) {
        const auto& entry = quitTargets.at(key);
        auto parent = quitTargets.find(parentId);
        // Hide same-executable child processes such as browser renderers.
        if (parent != quitTargets.end() && parent->second.app.path == entry.app.path &&
            CompareFileTime(&parent->second.created, &entry.created) <= 0) continue;
        add(key, entry.app.path, tr(L"Background process") + L"  ·  " +
                                     fs::path(entry.app.path).filename().wstring(), false);
    }
    std::stable_sort(source.begin() + first, source.end(),
                     [](const Item& a, const Item& b) { return a.name < b.name; });
}

void AppCore::forceQuit(const Item& item) {
    if ((screen != Screen::ForceQuit && !inlineQuit) || !available(L"force-quit") || testing) return;
    if (inlineQuit && (!current() || current()->id != item.id || current()->value != item.value)) return;
    auto it = quitTargets.find(item.id);
    if (it == quitTargets.end() || it->second.app.path != item.value ||
        (it->second.app.window && !it->second.app.valid())) {
        report(tr(L"Window closed"));
        return;
    }
    auto endProcess = [this, entry = it->second] {
        if (!available(L"force-quit") || !enabled(L"pack:force-quit") ||
            (desktopTest && !testQuitPids.count(entry.app.pid))) return;
        // Verify the original process on the same handle used to end it, even if its PID was reused.
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE | PROCESS_TERMINATE,
                                   FALSE, entry.app.pid));
        auto live = inspectApplication(process.h, entry.app.window);
        if (!live || live->app.pid != entry.app.pid || live->app.path != entry.app.path ||
            CompareFileTime(&live->created, &entry.created) != 0 || !TerminateProcess(process.h, 1)) {
            report(tr(L"Application changed or Windows denied access."));
            return;
        }
        hide(false);
    };
    if (inlineQuit) {
        endProcess();
        return;
    }
    auto name = fs::path(it->second.app.path).filename().wstring();
    auto question = tr(L"Force Quit") + L"  ·  " + name + L"  (PID " + item.id + L")\n" +
                    tr(L"All windows of this process will close. Unsaved work will be lost.");
    confirm(question, std::move(endProcess));
}

std::vector<AppWindow> AppCore::appWindows(const Item& item) const {
    std::vector<AppWindow> matches;
    if (item.kind != Kind::App || !item.identity) return matches;
    const auto& info = *item.identity;
    if (info.path.empty() && info.appId.empty()) return matches;
    auto match = [&](HWND w, const Str& path) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (!pid || path.empty() || sharedHost(path)) return;
        if (info.path == lower(path) || sameAppId(pid, info.appId)) matches.push_back({w, pid, path});
    };
    if (desktopTest) {
        if (testAppWindow) match(testAppWindow, processPath(testAppWindow));
    } else {
        for (const auto& win : windows())
            match(reinterpret_cast<HWND>(_wcstoui64(win.id.c_str(), nullptr, 10)), win.value);
    }
    return matches;
}

void AppCore::appAction(Item item, AppAction mode) {
    if (item.kind != Kind::App || !available(item.id)) return;
    if (mode == AppAction::New || mode == AppAction::Admin) {
        if (mode == AppAction::Admin && !item.canElevate()) return;
        hide(false);
        if (desktopTest) {
            testAppAction = mode;
            pendingQuery = item.value;
            return;
        }
        if (!launch(item.value, {}, mode == AppAction::Admin ? L"runas" : nullptr, item.shellId))
            report(tr(L"Could not open application"));
        return;
    }
    auto matches = appWindows(item);
    if (matches.empty() || !matches.front().valid()) {
        report(tr(L"Window closed"));
        return;
    }
    if (mode == AppAction::Switch) {
        hide(false);
        bring(matches.front().window);
        if (desktopTest) testAppAction = mode;
        return;
    }
    if (relaunch) {
        report(tr(L"Waiting for the application to close"));
        return;
    }
    auto title = tr(mode == AppAction::Quit ? L"Quit Application" : L"Restart Application");
    auto question =
        title + L"  ·  " + item.title + L"\n" + tr(L"Close all matching windows? Save your work first.");
    confirm(question, [this, item, mode, matches = std::move(matches)] {
        if (!available(item.id) || relaunch) return;
        auto live = appWindows(item);
        for (auto& window : matches) {
            if (!window.valid() || std::none_of(live.begin(), live.end(), [&](auto& foundWindow) {
                    return foundWindow.window == window.window && foundWindow.pid == window.pid;
                })) {
                report(tr(L"Window closed"));
                return;
            }
        }
        hide(false);
        for (auto& window : matches) {
            if (!PostMessageW(window.window, WM_CLOSE, 0, 0)) {
                report(tr(L"Could not close application"));
                return;
            }
        }
        if (desktopTest) testAppAction = mode;
        if (mode == AppAction::Restart) {
            closing = matches;
            relaunch = item;
            closeDeadline = GetTickCount64() + 30000;
            SetTimer(hwnd, timerRestart, 250, nullptr);
        }
    });
}

void AppCore::checkRestart() {
    if (!relaunch) return;
    bool timeout = GetTickCount64() >= closeDeadline;
    if (!timeout && std::any_of(closing.begin(), closing.end(), [](auto& w) { return w.valid(); })) return;
    KillTimer(hwnd, timerRestart);
    auto item = std::move(*relaunch);
    relaunch.reset();
    closing.clear();
    if (timeout || !appWindows(item).empty() || !available(item.id)) {
        report(tr(L"Restart cancelled"));
        return;
    }
    if (desktopTest)
        pendingQuery = item.value;
    else if (!launch(item.value, {}, nullptr, item.shellId))
        report(tr(L"Could not open application"));
}
}
