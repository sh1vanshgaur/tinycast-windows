#include <winsock2.h>
#include "core.h"
#include <fstream>
#include <shlwapi.h>
#include <msopc.h>
#include <psapi.h>
#include <chrono>
#include <stdexcept>

namespace tc {
namespace {
struct Desktop {
    bool open() {
        const Str name = L"TinycastTest-" + guid();
        auto initial = GetThreadDesktop(GetCurrentThreadId());
        auto desk = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        return desk && desk != initial && SetThreadDesktop(desk) &&
               GetThreadDesktop(GetCurrentThreadId()) == desk;
    }
};
struct ChatFixture {
    SOCKET listener = INVALID_SOCKET;
    std::future<bool> server;
    Str start() {
        WSADATA startup{};
        if (WSAStartup(MAKEWORD(2, 2), &startup)) return {};
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof addr;
        if (bind(listener, reinterpret_cast<sockaddr*>(&addr), size) || listen(listener, 1) ||
            getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &size))
            return {};
        server = std::async(std::launch::async, [s = listener] {
            fd_set pending{};
            FD_ZERO(&pending);
            FD_SET(s, &pending);
            timeval timeout{8, 0};
            if (select(0, &pending, nullptr, nullptr, &timeout) != 1) return false;
            auto connection = accept(s, nullptr, nullptr);
            if (connection == INVALID_SOCKET) return false;
            DWORD interval = 4000;
            setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&interval),
                       sizeof interval);
            std::string request;
            char block[2048];
            while (request.size() < 16384 && request.find("widget question") == std::string::npos) {
                int n = recv(connection, block, sizeof block, 0);
                if (n < 1) break;
                request.append(block, n);
            }
            std::string head =
                "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n";
            std::string event = "data: {\"choices\":[{\"delta\":{\"content\":\"";
            std::string end = "\"}}]}\r\n\r\n";
            auto first = head + event + "Hello" + end + event + "\xe2";
            send(connection, first.data(), int(first.size()), 0);
            Sleep(400);
            auto second = std::string("\x9c\x93") + end + "data: [DONE]\n\n";
            send(connection, second.data(), int(second.size()), 0);
            closesocket(connection);
            return request.find("widget question") != std::string::npos &&
                   request.find("Authorization:") == std::string::npos &&
                   request.find("\"stream\":true") != std::string::npos;
        });
        return L"http://127.0.0.1:" + to_wstring(ntohs(addr.sin_port)) + L"/chat/completions";
    }
    ~ChatFixture() {
        if (server.valid()) server.wait();
        if (listener != INVALID_SOCKET) closesocket(listener);
        WSACleanup();
    }
};
// Small scripted origin for transport tests. No network interface except loopback.
struct Origin {
    SOCKET listener = INVALID_SOCKET;
    std::future<bool> task;
    Str url;
    std::vector<std::string> requests;
    Origin() {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data)) return;
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int len = sizeof addr;
        if (bind(listener, reinterpret_cast<sockaddr*>(&addr), len) || listen(listener, 4) ||
            getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &len))
            return;
        url = L"http://127.0.0.1:" + to_wstring(ntohs(addr.sin_port)) + L"/service";
    }
    void serve(std::vector<std::string> responses) {
        task = std::async(std::launch::async, [this, responses = std::move(responses)] {
            for (auto& body : responses) {
                fd_set pending{};
                FD_ZERO(&pending);
                FD_SET(listener, &pending);
                timeval timeout{6, 0};
                if (select(0, &pending, nullptr, nullptr, &timeout) != 1) return false;
                auto sock = accept(listener, nullptr, nullptr);
                if (sock == INVALID_SOCKET) return false;
                DWORD interval = 3000;
                setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&interval),
                           sizeof interval);
                std::string request;
                char block[4096];
                while (request.size() < 65536) {
                    int n = recv(sock, block, sizeof block, 0);
                    if (n <= 0) break;
                    request.append(block, n);
                    auto end = request.find("\r\n\r\n");
                    if (end == std::string::npos) continue;
                    auto at = request.find("Content-Length: ");
                    size_t size = at == std::string::npos ? 0 : size_t(atoi(request.c_str() + at + 16));
                    if (request.size() >= end + 4 + size) break;
                }
                requests.push_back(request);
                std::string header = body.empty() ? "HTTP/1.1 202 Accepted\r\n" : "HTTP/1.1 200 OK\r\n";
                header += "Connection: close\r\nContent-Type: application/json\r\nMcp-Session-Id: "
                          "test123\r\nContent-Length: " +
                          std::to_string(body.size()) + "\r\n\r\n";
                auto data = header + body;
                size_t sent = 0;
                while (sent < data.size()) {
                    auto n = send(sock, data.data() + sent, int(data.size() - sent), 0);
                    if (n <= 0) break;
                    sent += n;
                }
                closesocket(sock);
                if (sent != data.size()) return false;
            }
            return true;
        });
    }
    ~Origin() {
        if (listener != INVALID_SOCKET) closesocket(listener);
        if (task.valid()) task.wait();
        WSACleanup();
    }
};

struct Session {
    AppCore app;
    HWND client = nullptr;
    std::ofstream& log;
    int& passed;
    Session(std::ofstream& output, int& count) : log(output), passed(count) {}
    void check(bool ok, const char* label) {
        if (!ok) {
            log << "Screen " << int(app.screen) << ", query " << utf8(app.query) << ", notice "
                << utf8(app.notice) << ", response " << utf8(app.aiResponse) << ", first "
                << (app.current() ? utf8(app.current()->title) : "-") << std::endl;
            throw std::runtime_error(label);
        }
        ++passed;
        log << "PASS  " << label << std::endl;
    }
    void drain() {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) app.dispatch(msg);
    }
    template <class F> bool wait(F condition, int ms = 4000) {
        auto until = GetTickCount64() + ms;
        do {
            drain();
            if (condition()) return true;
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
        } while (GetTickCount64() < until);
        return false;
    }
    void key(int vk, int mod = 0, HWND field = nullptr) {
        BYTE state[256]{};
        state[VK_CONTROL] = mod & MOD_CONTROL ? 128 : 0;
        state[VK_SHIFT] = mod & MOD_SHIFT ? 128 : 0;
        state[VK_MENU] = mod & MOD_ALT ? 128 : 0;
        SetKeyboardState(state);
        // TranslateMessage uses the transition bit even for synthetic key releases.
        auto scan = MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC) << 16;
        PostMessageW(field ? field : app.edit, WM_KEYDOWN, vk, LPARAM(scan | 1u));
        PostMessageW(field ? field : app.edit, WM_KEYUP, vk, LPARAM(scan | 0xc0000001u));
        drain();
        BYTE clear[256]{};
        SetKeyboardState(clear);
    }
    void type(const Str& text, HWND field = nullptr) {
        for (wchar_t c : text) PostMessageW(field ? field : app.edit, WM_CHAR, c, 1);
        drain();
    }
    void open(const fs::path& path) {
        app.folder = path;
        app.desktopTest = true;
        bool created = app.create(false);
        if (!created)
            log << "Window " << app.hwnd << ", edit " << app.edit << ", database " << app.db.connection
                << std::endl;
        check(created, "create native palette with scratch databases");
        app.db.set(L"scope", path.wstring());
        app.scope = path;
        client = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE | ES_MULTILINE, 10, 10,
                                 500, 260, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        check(client != nullptr, "create second native window");
        SetActiveWindow(client);
        SetFocus(client);
        drain();
    }
    void toggle() {
        PostMessageW(app.hwnd, WM_HOTKEY, 1, MAKELPARAM(MOD_ALT, VK_SPACE));
        drain();
    }
    ~Session() {
        auto editors = app.editors;
        for (auto w : editors) DestroyWindow(w);
        if (app.hwnd) DestroyWindow(app.hwnd);
        if (client) DestroyWindow(client);
    }
    void forceQuitChecks() {
        search(L"Manage Extensions");
        key(VK_RETURN);
        type(L"Force Quit");
        key(VK_RETURN);
        check(!app.available(L"force-quit"), "disable Force Quit from Manage Extensions");
        key(VK_RETURN);
        check(app.available(L"force-quit"), "re-enable Force Quit");
        wchar_t desk[128]{};
        DWORD needed = 0;
        check(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desk, sizeof desk,
                                       &needed) && Str(desk).rfind(L"TinycastTest-", 0) == 0,
              "restrict force quit fixture to the private desktop");
        auto exe = app.folder / L"DraftPad.exe";
        fs::copy_file(executable(), exe);
        STARTUPINFOW startup{};
        startup.cb = sizeof startup;
        startup.lpDesktop = desk;
        auto start = [&](Handle& child, bool trayOnly = false) {
            PROCESS_INFORMATION info{};
            Str line = L"\"" + exe.wstring() + L"\" --test-service " +
                       (trayOnly ? L"tray-fixture" : L"quit-fixture");
            check(CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                 app.folder.c_str(), &startup, &info) != FALSE,
                  "launch a disposable application");
            child.h = info.hProcess;
            CloseHandle(info.hThread);
            app.testQuitPids.insert(info.dwProcessId);
            if (trayOnly) return to_wstring(info.dwProcessId);
            check(wait([&] {
                      auto list = windows();
                      return std::count_if(list.begin(), list.end(), [&](const Item& w) {
                          DWORD owner = 0;
                          GetWindowThreadProcessId(reinterpret_cast<HWND>(_wcstoui64(w.id.c_str(), nullptr, 10)),
                                                   &owner);
                          return owner == info.dwProcessId && lower(w.value) == lower(exe.wstring());
                      }) == 2;
                  }), "discover both test windows");
            return to_wstring(info.dwProcessId);
        };
        Handle process;
        auto pid = start(process);
        search(L"force quit DraftPad");
        check(app.current() && app.current()->id == L"force-quit", "force quit prefix opens the review list");
        key(VK_RETURN);
        check(app.screen == Screen::ForceQuit && app.query == L"DraftPad" && app.rows.size() == 1 &&
                  app.current() && app.current()->id == pid, "group windows by process and prefilter");
        snapshot(L"force-quit");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm && app.prompt.find(L"DraftPad.exe") != Str::npos &&
                  app.prompt.find(pid) != Str::npos, "warn with the actual filename and process ID");
        snapshot(L"force-quit-confirm");
        BYTE held[256]{};
        held[VK_CONTROL] = 128;
        SetKeyboardState(held);
        PostMessageW(app.edit, WM_KEYDOWN, VK_RETURN, (1 << 30) | 1);
        drain();
        check(app.screen == Screen::Confirm && WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT,
              "holding Ctrl+Enter cannot auto-confirm a force quit");
        key(VK_RETURN);
        check(app.screen == Screen::ForceQuit && WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT,
              "plain Enter cancels force quit");
        app.quitTargets.at(pid).created.dwLowDateTime ^= 1;
        key(VK_RETURN);
        key(VK_RETURN, MOD_CONTROL);
        check(app.visible && app.screen == Screen::ForceQuit && !app.notice.empty(),
              "reject a stale process identity even when PID, path and window match");
        DWORD code = 0;
        if (GetExitCodeProcess(process.h, &code) && code != STILL_ACTIVE)
            log << "Unexpected DraftPad exit code " << code << std::endl;
        check(WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT, "stale selection leaves DraftPad running");
        search(L"end task");
        key(VK_RETURN);
        type(L"Project notes");
        key(VK_F5);
        check(app.screen == Screen::ForceQuit && app.current() && app.current()->id == pid,
              "refresh and filter by a window title");
        key(VK_RETURN);
        key(VK_ESCAPE);
        check(app.screen == Screen::ForceQuit && WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT,
              "Escape cancels force quit");
        search(L"force quit");
        key(VK_RETURN);
        type(pid);
        check(app.current() && app.current()->id == pid, "filter by process ID");
        key(VK_RETURN);
        key(VK_RETURN, MOD_CONTROL);
        check(!app.visible && WaitForSingleObject(process.h, 4000) == WAIT_OBJECT_0 &&
                  GetExitCodeProcess(process.h, &code) && code == 1,
              "confirmed force quit ends the disposable process");
        app.testQuitPids.clear();

        Handle first, second;
        auto firstId = start(first);
        auto secondId = start(second);
        search(L"kill Project notes");
        check(app.inlineQuit && app.rows.empty(), "window title alone cannot trigger immediate termination");
        key(VK_RETURN);
        check(app.visible && app.rows.empty(), "no match refreshes without opening a web search");
        search(L"kill DraftPad");
        check(app.inlineQuit && app.screen == Screen::Home && app.rows.size() == 2 && !app.current(),
              "same-name processes appear as separate choices without a default");
        snapshot(L"kill-choices");
        key(VK_RETURN);
        check(app.current() && WaitForSingleObject(first.h, 0) == WAIT_TIMEOUT &&
                  WaitForSingleObject(second.h, 0) == WAIT_TIMEOUT, "ambiguous Enter does not guess a target");
        int index = app.rows.front().item.id == secondId ? 0 : 1;
        check(app.rows[index].item.id == secondId, "identify second process by PID");
        click(Click::Select, index);
        check(!app.visible && WaitForSingleObject(second.h, 4000) == WAIT_OBJECT_0 &&
                  GetExitCodeProcess(second.h, &code) && code == 1 &&
                  WaitForSingleObject(first.h, 0) == WAIT_TIMEOUT, "one click ends only the chosen instance");
        app.testQuitPids.erase(GetProcessId(second.h));
        search(L"kill " + firstId);
        check(app.inlineQuit && app.current() && app.current()->id == firstId, "exact process ID match");
        app.quitTargets.at(firstId).created.dwLowDateTime ^= 1;
        key(VK_RETURN);
        check(app.visible && !app.notice.empty() && WaitForSingleObject(first.h, 0) == WAIT_TIMEOUT,
              "one-step force quit also rejects a stale process");
        key(VK_ESCAPE);
        check(!app.inlineQuit && app.quitTargets.empty(), "clearing kill releases the cached targets");
        type(L"KILL   draftpad.exe");
        check(app.current() && app.current()->id == firstId, "case-insensitive executable match");
        key(VK_F5);
        check(app.current() && app.current()->id == firstId, "refresh keeps the inline filter");
        search(L"kill DraftPad");
        check(app.inlineQuit && app.current() && app.current()->id == firstId && app.rows.size() == 1,
              "unique name selects one process across two windows");
        snapshot(L"kill");
        PostMessageW(app.edit, WM_KEYDOWN, VK_RETURN, (1 << 30) | 1);
        drain();
        check(app.visible && WaitForSingleObject(first.h, 0) == WAIT_TIMEOUT, "ignore repeated Enter");
        key(VK_RETURN);
        check(!app.visible && WaitForSingleObject(first.h, 4000) == WAIT_OBJECT_0 &&
                  GetExitCodeProcess(first.h, &code) && code == 1, "one Enter ends a named process");
        app.testQuitPids.clear();

        exe = app.folder / L"TrayDesk.exe";
        fs::copy_file(executable(), exe);
        Handle tray;
        auto trayId = start(tray, true);
        HWND tool = nullptr;
        check(wait([&] {
                  tool = FindWindowW(L"STATIC", L"TrayDesk tool");
                  DWORD owner = 0;
                  return tool && GetWindowThreadProcessId(tool, &owner) && owner == GetProcessId(tray.h) &&
                         IsWindowVisible(tool) && (GetWindowLongPtrW(tool, GWL_EXSTYLE) & WS_EX_TOOLWINDOW);
              }), "disposable tray app has only a tool window");
        search(L"kill TrayDesk");
        check(app.current() && app.current()->id == trayId && app.rows.size() == 1 &&
                  !app.quitTargets.at(trayId).app.window && app.rows.front().heading == L"Background Processes",
              "find a tool-window app by process name without a normal window");
        snapshot(L"kill-background");
        PostMessageW(tool, WM_CLOSE, 0, 0);
        check(wait([&] { return !IsWindow(tool); }) && WaitForSingleObject(tray.h, 0) == WAIT_TIMEOUT,
              "tray process stays alive without windows");
        search(L"kill");
        key(VK_RETURN);
        type(L"TrayDesk");
        check(app.screen == Screen::ForceQuit && app.current() && app.current()->id == trayId,
              "full list includes a windowless process");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm && app.prompt.find(L"TrayDesk.exe") != Str::npos,
              "windowless target uses confirmation from the full list");
        key(VK_ESCAPE);
        search(L"kill " + trayId);
        check(app.current() && app.current()->id == trayId, "find a background process by PID");
        app.quitTargets.at(trayId).created.dwLowDateTime ^= 1;
        key(VK_RETURN);
        check(app.visible && !app.notice.empty() && WaitForSingleObject(tray.h, 0) == WAIT_TIMEOUT,
              "reject reused background process IDs");
        search(L"kill TrayDesk.exe");
        check(app.current() && app.current()->id == trayId, "find background executable by filename");
        click(Click::Select, 0);
        check(!app.visible && WaitForSingleObject(tray.h, 4000) == WAIT_OBJECT_0 &&
                  GetExitCodeProcess(tray.h, &code) && code == 1, "one click ends a windowless test process");
        app.testQuitPids.clear();
    }
    void dailyTools() {
        search(L"manage extensions");
        key(VK_RETURN);
        check(app.screen == Screen::ExtensionManager && !app.extensions.live && !app.extensions.watch,
              "manage included extensions without a watcher or child process");
        snapshot(L"extension-manager");
        type(L"Text Tools");
        key(VK_RETURN);
        check(!app.available(L"words") && app.available(L"epoch"), "disable one pack independently");
        key(VK_RETURN);
        check(app.available(L"words"), "re-enable text tools");
        search(L"words Hello Tinycast");
        check(app.current() && app.current()->value == L"2 words · 14 characters", "inline word count");
        auto recent = app.recentSearches;
        key(VK_RETURN);
        check(app.readClipboard() == L"2 words · 14 characters" && app.recentSearches == recent,
              "copy count without storing source text");
        search(L"upper Mixed Case");
        check(app.current() && app.current()->value == L"MIXED CASE", "inline case conversion");
        search(L"slug Hello, Tinycast!");
        check(app.current() && app.current()->value == L"hello-tinycast", "inline URL slug");
        search(L"cleanurl https://example.com/proj?utm_source=x&keep=1&FBCLID=2#heading");
        check(app.current() && app.current()->value == L"https://example.com/proj?keep=1#heading",
              "clean tracking parameters but keep content and fragment");
        snapshot(L"clean-url");
        search(L"urlencode C++ & tea");
        check(app.current() && app.current()->value == L"C%2B%2B%20%26%20tea", "URL encode");
        search(L"urldecode C%2B%2B%20%26%20tea");
        check(app.current() && app.current()->value == L"C++ & tea", "URL decode");
        search(L"epoch 1700000000000");
        check(app.current() && app.current()->value == when(L"%Y-%m-%d %H:%M:%S", 1700000000),
              "Unix milliseconds to local clock");
        search(L"uuid");
        key(VK_RETURN);
        auto uuid = app.readClipboard();
        check(uuid.size() == 36 && uuid[8] == L'-' && uuid[13] == L'-', "copy generated UUID on demand");
        search(L"maps Central Park");
        check(app.current() && app.current()->id == L"maps", "inline Maps search");
        key(VK_RETURN, MOD_CONTROL);
        check(app.readClipboard() == L"https://www.google.com/maps/search/?api=1&query=Central%20Park",
              "copy map link without opening browser");
        search(L"wiki C++");
        key(VK_RETURN);
        check(app.pendingQuery == L"https://en.wikipedia.org/wiki/Special:Search?search=C%2B%2B",
              "open escaped Wikipedia query");
        app.pendingQuery.clear();
        search(L"Manage Extensions");
        key(VK_RETURN);
        type(L"Palette Colors");
        key(VK_RETURN);
        check(app.available(L"builtin:colors") && !app.extensions.live, "enable bundled native command");
        search(L"Browse Palette Colors");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm, "bundled native command requires confirmation");
        key(VK_RETURN, MOD_CONTROL);
        check(wait([&] { return app.screen == Screen::Extension && app.rows.size() == 6; }),
              "run bundled native command without copying files");
        key(VK_ESCAPE, MOD_CONTROL);
        app.db.set(L"pack:colors", L"0");
        app.refresh();
        check(!app.extensions.live && !app.available(L"builtin:colors"), "stop native command on close");

        Origin origin;
        app.testRateUrl = origin.url;
        search(L"$25 to INR");
        check(app.current() && app.current()->id == L"rates" && !app.rateJob.valid(), "prompt before network");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm, "ask for exchange rate consent");
        key(VK_RETURN);
        check(!app.ratesEnabled && !app.rateJob.valid(), "refuse online rates");
        origin.serve({R"({"success":true,"source":"USD","timestamp":1700000000,"quotes":{"USDEUR":0.8,"USDINR":80,"USDJPY":150.123456789}})"});
        key(VK_RETURN);
        key(VK_RETURN, MOD_CONTROL);
        check(wait([&] { return !app.rateJob.valid() && app.current() && app.current()->id == L"currency"; }) &&
                  app.current()->value == L"2000" && app.current()->detail == L"INR" && app.currencyCard &&
                  app.rateDate == L"2023-11-14" && app.currencyCard->updated == app.rateTime &&
                  app.currencyCard->caption == L"Updated less than a minute ago",
              "show time since successful download and retain the provider date");
        check(origin.task.get() && origin.requests.size() == 1 && origin.requests.front().find("GET /service HTTP") == 0,
              "one table request with no search terms");
        key(VK_RETURN);
        check(app.readClipboard() == L"2000", "copy currency number alone");
        check(app.db.scalar("SELECT answer FROM calculations WHERE input='$25 to INR'") == L"2000",
              "calculator history keeps the query and unformatted answer");
        app.rates[L"inr"] = 92.9028;
        app.homeCurrency = L"inr";
        search(L"25 usd");
        check(app.currencyCard && app.currencyCard->from.amount == L"$ 25.00" &&
                  app.currencyCard->from.name == L"US Dollar" && app.currencyCard->to.amount == L"₹ 2,322.57" &&
                  app.currencyCard->to.name == L"Indian Rupee" && app.current()->value == L"2322.57",
              "display local currency with names and symbols without changing the copy value");
        snapshot(L"currency");
        app.currencyCard->updated = time(nullptr) - 320;
        SendMessageW(app.hwnd, WM_TIMER, timerWidgets, 0);
        check(app.currencyCard->caption == L"Updated 5 minutes ago" && !app.rateJob.valid() &&
                  app.current()->value == L"2322.57" && app.query == L"25 usd",
              "age an open currency card without refreshing the rates or changing the query");
        snapshot(L"currency-minutes");
        app.light = true;
        app.rateTime = time(nullptr) - 7500;
        search(L"123456.5 usd to INR");
        check(app.currencyCard && app.currencyCard->from.amount == L"$ 123,456.50" &&
                  app.currencyCard->to.amount.find(L"₹ 1,14,") == 0 &&
                  app.currencyCard->caption == L"Updated 2 hours ago", "group both sides of a large conversion");
        snapshot(L"currency-light");
        app.readSettings();
        check(app.rates.at(L"jpy") == 150.123456789, "preserve precision in rate cache");
        search(L"₹400 in euros");
        check(app.current() && app.current()->value == L"4" && !app.rateJob.valid(), "cached cross-rate conversion");
        key(VK_RETURN, MOD_CONTROL);
        check(app.query == L"4", "reuse currency result as input");

        origin.serve({"invalid"});
        app.rateTime = app.rateAttempt = time(nullptr) - 90000;
        search(L"USD to INR");
        check(wait([&] { return !app.rateJob.valid() && app.rateFailed; }) && app.current() &&
                  app.current()->value == L"80" && app.currencyCard && app.currencyCard->from.amount == L"$ 1.00" &&
                  app.currencyCard->caption == L"Cached · 1 day ago",
              "failed refresh preserves the age of the offline value");
        snapshot(L"currency-cached");
        search(L"1 EUR to INR");
        check(!app.rateJob.valid() && app.current() && app.current()->value == L"100",
              "back off after a failed download");
        action(L"Reverse Conversion");
        check(app.query == L"100 INR to EUR" && app.current() && app.current()->value == L"1",
              "reverse the currency calculation");
        action(L"Copy with Currency");
        check(app.readClipboard() == L"1 EUR", "copy numeric value with currency code");
        search(L"");
        key(VK_OEM_COMMA, MOD_CONTROL);
        type(L"Download exchange rates");
        key(VK_RETURN);
        check(!app.ratesEnabled && app.rates.empty() && app.db.scalar("SELECT count(*) FROM rates") == L"0",
              "turning off rates clears stored quotes");
        app.testRateUrl.clear();
    }
    void integrations() {
        for (auto& [code, name] : languages()) {
            if (code == L"en" || code == L"system") continue;
            Language language;
            language.load(code);
            check(!name.empty() && language.code == code && language.labels.size() > 290 &&
                      language.text(L"Search for apps and commands…") != L"Search for apps and commands…",
                  "load localized launcher resource");
            CurrencyCard card{{}, {}, 1000, false};
            check(card.updateCaption(language, 1300) && card.caption.find(L"{age}") == Str::npos &&
                      card.caption.find(L"Updated") == Str::npos && card.caption != language.text(L"Cached"),
                  "localize relative currency age");
        }
        search(L"");
        key(VK_OEM_COMMA, MOD_CONTROL);
        type(L"Language");
        key(VK_RETURN);
        check(app.screen == Screen::Languages, "browse language names");
        type(L"日本語");
        key(VK_RETURN);
        check(app.language.code == L"ja", "switch display language without restart");
        search(L"");
        snapshot(L"japanese");
        type(L"Search Notes");
        check(app.current() && app.current()->id == L"search-notes", "English aliases remain searchable");
        app.db.set(L"language", L"en");
        app.refresh();
        app.startWithoutClipboard = true;
        app.refresh();
        check(!app.capture && !app.available(L"clipboard-history") && app.enabled(L"clipboard"),
              "session clipboard pause leaves saved preference unchanged");
        app.startWithoutClipboard = false;
        app.refresh();

        auto dir = app.folder / L"Extensions" / L"inspector.tcext" / L"Contents";
        fs::create_directories(dir / L"Windows");
        fs::create_directories(dir / L"Resources");
        auto program = dir / L"Windows" / L"inspector.exe";
        fs::copy_file(executable(), program);
        auto manifest = dir / L"Resources" / L"extension.json";
        check(
            writeFile(
                manifest,
                LR"({"id":"inspector","api":"1.0","name":"Windows fixture","commands":[{"name":"test","title":"Inspect Sample","mode":"view","arguments":[{"title":"Topic","name":"topic","required":true}]}]})"),
            "create native extension bundle");
        app.db.set(L"extensions", L"1");
        app.services();
        check(wait([&] { return app.extensions.commands.size() == 1; }),
              "discover manifest without launching");
        search(L"Inspect Sample");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm && !app.extensions.live, "extension requires launch consent");
        key(VK_RETURN);
        check(!app.extensions.live, "decline extension");
        key(VK_RETURN);
        key(VK_RETURN, MOD_CONTROL);
        check(app.screen == Screen::Prompt, "extension argument prompt");
        type(L"Test");
        key(VK_RETURN);
        check(wait([&] { return app.current() && app.current()->title == L"Inspect this"; }),
              "framed extension process renders a list");
        type(L"find");
        check(wait([&] {
                  return app.extensions.revision == 3 && app.current() &&
                         app.current()->title == L"Search received";
              }),
              "extension search and stale render guard");
        snapshot(L"extension");
        key(VK_RETURN);
        check(wait([&] { return app.extensions.revision == 4 && app.rows.size() == 2; }),
              "render form after extension action");
        key(VK_RETURN);
        key('A', MOD_CONTROL);
        type(L"Sam");
        key(VK_RETURN);
        key(VK_DOWN);
        key(VK_RETURN);
        check(wait([&] { return app.extensions.revision == 5 && app.preview == L"Saved Sam"; }),
              "submit native form and display detail");
        key(VK_RETURN);
        check(wait([&] { return app.extensions.revision == 6 && app.rows.size() == 3; }) &&
                  app.rows[2].col == 2,
              "extension grid uses manifest column count");
        key(VK_RIGHT);
        key(VK_RETURN);
        check(wait([&] { return app.screen == Screen::Confirm; }), "confirm extension clipboard access");
        key(VK_RETURN);
        check(app.readClipboard() != L"Confirmed extension copy", "decline extension clipboard write");
        key(VK_RETURN);
        check(wait([&] { return app.screen == Screen::Confirm; }), "request clipboard access again");
        key(VK_RETURN, MOD_CONTROL);
        check(app.readClipboard() == L"Confirmed extension copy", "allow single extension clipboard write");
        key(VK_ESCAPE);
        check(!app.extensions.live && app.extensions.items.empty(), "release extension process on back");
        check(writeFile(manifest, LR"({"id":"../invalid","api":"1.0"})") &&
                  wait([&] { return app.extensions.commands.empty(); }),
              "watch bundle changes and reject unsafe ID");
        auto local = app.folder / L"Extensions" / L"docs.tcext" / L"Contents" / L"Resources";
        fs::create_directories(local);
        check(writeFile(local / L"extension.json",
                        LR"({"api":"1.0","id":"docs","name":"Docs","type":"search","commands":[{"name":"find","title":"Find Manuals","url":"https://example.org/search?q={query}"},{"name":"bad","title":"Bad URL","url":"file:///{query}"}]})") &&
                  wait([&] { return app.available(L"ext:docs:find"); }) && !app.available(L"ext:docs:bad"),
              "load search extension without executable and reject non-HTTPS template");
        search(L"Find Manuals");
        key(VK_RETURN);
        check(app.screen == Screen::Prompt && !app.extensions.live, "prompt locally for extension search");
        type(L"C++ & tea");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm && app.prompt.find(L"C%2B%2B%20%26%20tea") != Str::npos,
              "show encoded search destination before opening");
        key(VK_RETURN, MOD_CONTROL);
        check(app.pendingQuery == L"https://example.org/search?q=C%2B%2B%20%26%20tea",
              "launch only confirmed extension link");
        app.pendingQuery.clear();
        search(L"Manage Extensions");
        key(VK_RETURN);
        type(L"docs");
        check(app.current() && app.current()->id == L"bundle:docs",
              "extension name ranks ahead of fuzzy description matches");
        key(VK_RETURN);
        check(!app.available(L"ext:docs:find"), "disable one installed bundle");
        auto sample = executable().parent_path() / L"Examples" / L"colors.tcext";
        fs::copy(sample, app.folder / L"Extensions" / L"colors.tcext", fs::copy_options::recursive);
        check(wait([&] { return app.extensions.commands.count(L"ext:colors:browse"); }),
              "discover packaged Windows extension");
        search(L"Browse Palette Colors");
        key(VK_RETURN);
        key(VK_RETURN, MOD_CONTROL);
        check(wait([&] { return app.screen == Screen::Extension && app.rows.size() == 6; }),
              "launch packaged extension and render accents");
        type(L"Teal");
        check(app.current() && app.current()->title == L"Teal", "filter example extension locally");
        snapshot(L"colors");
        key(VK_RETURN);
        check(wait([&] { return app.screen == Screen::Confirm; }), "packaged extension requests permission");
        key(VK_RETURN, MOD_CONTROL);
        check(wait([&] { return app.notice.find(L"Copied hex code") != Str::npos; }) &&
                  app.readClipboard() == L"#4ED3DA",
              "packaged extension copies color and displays HUD");
        key(VK_ESCAPE, MOD_CONTROL);
        app.db.set(L"extensions", L"0");
        app.services();

        app.db.set(L"mcp", L"1");
        app.db.set(L"ai", L"1");
        app.refresh();
        search(L"MCP Servers");
        key(VK_RETURN);
        type(L"Add Local Server");
        key(VK_RETURN);
        check(app.screen == Screen::Prompt, "MCP local server setup");
        type(L"local");
        key(VK_RETURN);
        type(program.wstring());
        key(VK_RETURN);
        type(L"--test-service mcp");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm && app.db.scalar("SELECT count(*) FROM servers") == L"0",
              "local MCP executable requires confirmation");
        key(VK_RETURN, MOD_CONTROL);
        check(app.db.scalar("SELECT name FROM servers") == L"local", "save approved server");
        for (int permission = 0; permission < 4; ++permission) {
            bool allow = permission > 0;
            Origin provider;
            provider.serve(
                {R"({"choices":[{"message":{"role":"assistant","tool_calls":[{"id":"call_1","type":"function","function":{"name":"local__echo","arguments":"{\"text\":\"hello\"}"}}]}}]})",
                 R"({"choices":[{"message":{"role":"assistant","content":"Finished."}}]})"});
            app.db.set(L"endpoint", provider.url);
            if (permission == 3) {
                type(L"followup");
                key(VK_RETURN);
            } else {
                search(L"tool question");
                key(VK_TAB);
            }
            if (permission != 3) {
                check(wait([&] { return app.screen == Screen::Confirm && app.pendingTool; }, 6000) &&
                          app.prompt.find(L"local__echo") != Str::npos &&
                          app.prompt.find(L"hello") != Str::npos,
                      "show proposed tool name and arguments");
                if (allow) snapshot(L"tool-approval");
                key(VK_RETURN, permission == 2 ? MOD_CONTROL | MOD_SHIFT : allow ? MOD_CONTROL : 0);
            }
            check(wait([&] { return !app.aiJob.valid(); }) && app.aiResponse == L"Finished.",
                  "resume conversation after tool decision");
            check(provider.task.get() && provider.requests[0].find("local__echo") != std::string::npos &&
                      provider.requests[1].find(allow ? "echo received" : "Call declined") !=
                          std::string::npos,
                  allow ? "return approved stdio tool result to provider" : "refuse tool without executing");
        }
        check(app.chatGrants.size() == 1 &&
                  app.db.scalar("SELECT count(*) FROM messages WHERE body LIKE '%echo received%'") == L"0",
              "allow this chat without persisting tool payloads");
        app.db.set(L"mcp", L"0");
        app.services();
        app.reply = std::make_shared<Reply>();
        app.configureTools();
        check(app.reply->servers.empty() && app.chatGrants.empty(),
              "turning off MCP drops grants and prevents launch");
        app.reply.reset();
        Origin http;
        http.serve(
            {R"({"jsonrpc":"2.0","id":1,"result":{"protocolVersion":"2025-06-18","capabilities":{"tools":{}}}})",
             "", R"({"jsonrpc":"2.0","id":3,"result":{"tools":[]}})"});
        McpConnection connection;
        connection.destination = http.url;
        std::atomic<bool> stop{false};
        check(connection.initialize(stop) && !connection.call(L"tools/list", L"{}", stop).empty() &&
                  http.task.get() && http.requests[2].find("Mcp-Session-Id: test123") != std::string::npos &&
                  http.requests[2].find("MCP-Protocol-Version: 2025-06-18") != std::string::npos,
              "HTTP MCP handshake and session headers");
        check(!validEndpoint(L"http://example.org/") && !validEndpoint(L"https://user:pass@example.org/"),
              "reject cleartext remote servers and embedded credentials");
        app.db.set(L"mcp", L"0");
        app.db.exec("DELETE FROM servers");
        app.services();

        auto now = time(nullptr);
        auto stamp = when(L"%Y%m%dT%H%M%S", now + 86400);
        auto data = L"BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nDTSTART:" + stamp +
                    L"\r\nRRULE:FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR,SA,SU;COUNT=4\r\nEXDATE:" + stamp +
                    L"\r\nSUMMARY:Subscription fixture\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        Origin subscription;
        subscription.serve({utf8(data)});
        app.db.set(L"calendarFile", L"");
        app.db.set(L"calendarURL", subscription.url);
        app.readAgenda();
        // The previous file's change notification can arrive after the HTTP source takes over.
        auto queued = app.agendaPending;
        SendMessageW(app.hwnd, calendarWatchEvent, 0, 0);
        SendMessageW(app.hwnd, WM_TIMER, timerCalendarReload, 0);
        check(!app.calendarWatch && app.agendaPending == queued,
              "ignore stale file notification after switching calendar source");
        check(calendarText(data, now).size() == 3, "parse four weekly instances minus excluded date");
        bool completed = wait([&] { return !app.agendaJob.valid() && !app.agendaPending; });
        if (!completed || app.agenda.size() != 3)
            log << "Calendar finished=" << completed << " pending=" << app.agendaPending
                << " entries=" << app.agenda.size() << " subscription served="
                << (subscription.task.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
                << std::endl;
        check(completed && app.agenda.size() == 3 && subscription.task.get() &&
                  app.agenda.front().title.find(L"Subscription fixture") != Str::npos,
              "subscription applies BYDAY and EXDATE");
        search(L"Subscription fixture");
        check(std::any_of(app.rows.begin(), app.rows.end(),
                          [](auto& row) { return row.item.kind == Kind::Event; }),
              "calendar search from launcher");
        app.db.set(L"calendarURL", L"");
        app.readAgenda();
        app.agenda = {Item(Kind::Event, L"ics:1", when(L"%Y-%m-%d %H:%M ", now) + L"Meeting",
                           L"https://meet.google.com.evil.example/room")};
        app.pendingQuery.clear();
        app.db.set(L"autoJoin", L"1");
        app.armed = now;
        app.calendarTick(now);
        check(app.pendingQuery.empty(), "auto-join skips lookalike hosts");
        app.agenda[0].value = L"https://meet.google.com/test";
        app.calendarTick(now);
        check(app.pendingQuery == app.agenda[0].value, "auto-join at browser boundary");
        app.pendingQuery.clear();
        app.calendarTick(now);
        check(app.pendingQuery.empty(), "no duplicate auto-join on second tick");
        app.db.set(L"autoJoin", L"0");
        app.agenda.clear();
        app.calendarTick(now);

        auto peer = app.folder / L"peer";
        auto share = app.folder / L"provider";
        auto remote = share / L"Tinycast Sync";
        fs::create_directories(peer / L"Notes");
        fs::create_directories(share);
        Db peerDb;
        check(peerDb.open(peer / L"Tinycast.db") && peerDb.init(), "open independent peer profile");
        auto note = app.folder / L"Notes" / L"Synced.md";
        auto id = guid();
        check(writeFile(note, L"first") && app.saveItem(Kind::Snippet, id, L"Synced snippet", L"original"),
              "create sync data");
        app.db.set(L"cloudFolder", share.wstring());
        app.db.set(L"cloud", L"1");
        app.syncCloud(true);
        check(wait([&] { return !app.cloud.task.valid(); }) && fs::exists(remote), "first cloud upload");
        auto incoming = mergeCloud(peer, remote, stop);
        check(incoming.downloads >= 3 && readFile(peer / L"Notes" / L"Synced.md") == L"first" &&
                  peerDb.scalar("SELECT body FROM items WHERE id=?", {id}) == L"original",
              "peer receives notes, settings and snippets");
        check(peerDb.get(L"cloud").empty() && peerDb.get(L"scripts").empty() &&
                  peerDb.get(L"endpoint").empty() && peerDb.scalar("SELECT count(*) FROM messages") == L"0",
              "exclude permission grants, endpoints and chats");
        check(writeFile(peer / L"Notes" / L"Synced.md", L"peer revision") &&
                  mergeCloud(peer, remote, stop).uploads == 1 &&
                  wait([&] { return readFile(note) == L"peer revision" && !app.cloud.task.valid(); }, 6000),
              "watch and download peer edit");
        app.disconnect();
        app.db.set(L"cloud", L"0");
        check(writeFile(note, L"local edit") && writeFile(peer / L"Notes" / L"Synced.md", L"other edit") &&
                  mergeCloud(peer, remote, stop).uploads == 1 &&
                  mergeCloud(app.folder, remote, stop).conflicts == 1 &&
                  fs::exists(app.folder / L"Sync Recovery") && readFile(note) == L"other edit",
              "concurrent changes preserve recovery copy");
        check(peerDb.exec("DELETE FROM items WHERE id=?", {id}) &&
                  mergeCloud(peer, remote, stop).uploads == 1 &&
                  mergeCloud(app.folder, remote, stop).downloads == 1 &&
                  app.db.scalar("SELECT body FROM items WHERE id=?", {id}).empty(),
              "sync explicit deletion marker");
        check(!applyDisplay(peerDb, LR"({"scripts":"1"})") && peerDb.get(L"scripts").empty(),
              "reject unauthorized synced setting");
        Origin releases;
        check(
            updateTest(app.folder, releases.url,
                       [&](const Str& keyText, const Str& feed, const std::string& binary) {
                           releases.serve({utf8(feed), binary});
                           app.db.set(L"feed", releases.url);
                           app.db.set(L"updateKey", keyText);
                           app.db.set(L"updates", L"1");
                           search(L"Check for Updates");
                           key(VK_RETURN);
                           check(wait([&] { return !app.updates.task.valid(); }, 8000) &&
                                     !app.updates.staged.file.empty() && releases.task.get() &&
                                     releases.requests.size() == 2,
                                 "download signed release and verify Windows executable");
                           app.db.set(L"updates", L"0");
                           app.db.set(L"feed", {});
                           app.db.set(L"updateKey", {});
                           return std::move(app.updates.staged);
                       }),
            "reject altered release metadata and binary, then replace a running test executable with backup");
        app.refresh();
    }

    void search(const Str& text) {
        if (app.visible) key(VK_ESCAPE, MOD_CONTROL);
        toggle();
        type(text);
    }
    void action(const Str& term) {
        key('K', MOD_CONTROL);
        type(term);
        key(VK_RETURN);
    }
    void create(const Str& command, const Str& title, const Str& body) {
        search(command);
        key(VK_RETURN);
        check(app.screen == Screen::Prompt, "creation title prompt");
        key('A', MOD_CONTROL);
        type(title);
        key(VK_RETURN);
        check(app.editors.size() == 1, "open editor");
        auto editor = *app.editors.begin();
        auto input = FindWindowExW(editor, nullptr, L"RICHEDIT50W", nullptr);
        if (!input) input = FindWindowExW(editor, nullptr, L"EDIT", nullptr);
        check(input != nullptr, "locate editor body");
        type(body, input);
        key('S', MOD_CONTROL, input);
        if (IsWindow(editor)) key(VK_ESCAPE, 0, input);
        check(app.editors.empty(), "save and close editor");
    }
    void click(Click wanted, int index) {
        for (const auto& hit : app.hits)
            if (hit.click == wanted && hit.index == index) {
                int x = int((hit.rect.x + hit.rect.w / 2 + Theme::shadow) * app.scale);
                int y = int((hit.rect.y + hit.rect.h / 2 + Theme::shadow) * app.scale);
                PostMessageW(app.hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
                PostMessageW(app.hwnd, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
                drain();
                return;
            }
        throw std::runtime_error("click target not found");
    }
    void snapshot(const Str& name) {
        check(app.canvas && app.canvas->save(executable().parent_path() / (name + L".png")),
              "capture layered desktop surface");
    }
    void launchChecks() {
        search(L"history clip");
        check(app.current() && app.current()->id == L"clipboard-history" && !app.fileIndex &&
                  !app.pendingFiles,
              "reversed command words without a file crawl");
        search(L"half left");
        check(app.current() && app.current()->title == L"Left Half", "shortest matching window action first");

        const auto link = guid();
        check(app.saveItem(Kind::Link, link, L"Search Docs",
                           L"https://example.org/?q={argument name=\"Topic\"}"),
              "create named inline query");
        search(L"Search Docs");
        action(L"Set Alias");
        check(app.screen == Screen::Prompt, "edit Quicklink alias");
        type(L"docs");
        key(VK_RETURN);
        search(L"DOCS  Windows & C++");
        check(app.current() && app.current()->id == link && app.current()->value == L"Windows & C++",
              "first result keeps case and punctuation after alias");
        snapshot(L"quicklink");
        key(VK_RETURN);
        check(!app.visible && app.pendingQuery == L"https://example.org/?q=Windows%20%26%20C%2B%2B",
              "open expanded alias without dialog");
        search(L"Search Docs Café");
        key(VK_RETURN, MOD_CONTROL);
        check(!app.visible && app.readClipboard() == L"https://example.org/?q=Caf%C3%A9",
              "copy UTF-8 URL from exact multi-word title");
        search(L"docs");
        key(VK_RETURN);
        check(app.screen == Screen::Prompt, "alias alone retains input prompt");
        key(VK_ESCAPE);
        check(app.saveItem(
                  Kind::Link, link, L"Search Docs",
                  L"https://example.org/{argument name=\"Topic\" | lowercase}/{argument options=\"en,fr\"}"),
              "refresh template metadata after editing");
        search(L"docs Win 11");
        action(L"Copy Link");
        check(app.screen == Screen::Prompt && app.options.size() == 2,
              "only remaining choice needs a prompt");
        key(VK_DOWN);
        key(VK_RETURN);
        check(!app.visible && app.readClipboard() == L"https://example.org/win%2011/fr",
              "action menu preserves query, transforms and copy mode");
        search(L"docs query");
        action(L"Hide from Search");
        search(L"docs query");
        check(std::none_of(app.rows.begin(), app.rows.end(), [&](auto& row) { return row.item.id == link; }),
              "hidden Quicklinks cannot intercept an alias with text");
        search(L"Lookup test");
        check(app.current() && app.current()->kind == Kind::Link, "simple query argument matches by title");
        key(VK_RETURN);
        check(app.pendingQuery == L"https://example.org/?q=test", "expand shorthand query");

        auto planning = app.folder / L"Planning";
        auto path = planning / L"Project Brief.md";
        auto second = planning / L"Project Brief Final.md";
        check(fs::create_directory(planning) && writeFile(path, L"notes") && writeFile(second, L"final"),
              "create similar files with spaces");
        search(L"project brief");
        check(!app.pendingFiles && !app.fileIndex, "ordinary searches leave the index unloaded");
        key('F', MOD_CONTROL);
        check(app.screen == Screen::Files && app.query == L"project brief" &&
                  wait([&] { return app.current() && app.current()->value == path.wstring(); }),
              "Ctrl+F carries the query into indexed file search");
        key(VK_ESCAPE);
        key(VK_ESCAPE);
        check(app.screen == Screen::Home && app.query == L"project brief" && !app.fileIndex,
              "back restores the launcher query and releases the index");
        search(L"file: brief project");
        check(app.screen == Screen::Home &&
                  wait([&] { return app.current() && app.current()->value == path.wstring(); }),
              "file prefix finds paths directly in the launcher");
        snapshot(L"files");
        key('K', MOD_CONTROL);
        check(std::none_of(app.actions.begin(), app.actions.end(),
                           [](auto& a) { return a.shortcut == L"Ctrl+P"; }),
              "temporary file results have no invalid catalog actions");
        key(VK_ESCAPE);
        key(VK_RETURN, MOD_CONTROL);
        check(app.readClipboard() == path.wstring() && !app.fileIndex,
              "copy exact path and release worker state");
        search(L"file: no-match");
        app.startFiles();
        key('A', MOD_CONTROL);
        type(L"file: Brief");
        check(wait([&] { return app.current() && app.current()->value == path.wstring(); }),
              "latest query wins over an earlier worker");
        auto index = app.fileIndex;
        key(VK_DOWN);
        check(app.current() && app.current()->value == second.wstring(), "select a second file");
        key('F', MOD_CONTROL);
        check(app.screen == Screen::Files && app.query == L"Brief" && app.fileIndex == index &&
                  !app.pendingFiles && !app.fileJob.valid() && app.preview == second.wstring(),
              "expand inline preview immediately with no new query or selection change");
        key(VK_RETURN, MOD_CONTROL | MOD_SHIFT);
        check(!app.visible && app.pendingQuery == second.wstring() && index->stopped,
              "show the selected path at the Explorer boundary");
        index.reset();
        search(L"");
        SetWindowTextW(app.edit, (planning.wstring() + L"\\").c_str());
        check(wait([&] { return app.current() && app.current()->kind == Kind::Folder; }) &&
                  app.primary() == L"Open Folder",
              "direct folder has a distinct open action");
        key(VK_TAB);
        check(app.screen == Screen::Files && app.preview == planning.wstring(),
              "Tab opens a file preview without sending paths to Quick AI");
        search(L"");
        auto quoted = L"\"" + path.wstring() + L"\"";
        SetWindowTextW(app.edit, quoted.c_str());
        check(wait([&] { return app.current() && app.current()->value == path.wstring(); }) &&
                  app.fileIndex && !app.fileIndex->ready && app.fileIndex->watches.empty(),
              "quoted absolute path resolves without indexing");
        key(VK_RETURN);
        check(!app.visible && app.pendingQuery == path.wstring(), "open direct path at the shell boundary");
        search(L"file: Brief");
        app.startFiles();
        key(VK_ESCAPE);
        type(L"sleep");
        check(wait([&] { return !app.fileJob.valid(); }) && !app.fileIndex && app.current() &&
                  app.current()->id == L"sleep",
              "abandoned work never replaces command results");
        app.db.set(L"files", L"0");
        app.buildCatalog();
        search(L"file: Brief");
        key('F', MOD_CONTROL);
        check(app.screen == Screen::Home && !app.pendingFiles && !app.fileIndex && !app.fileTerm(),
              "disabled file search blocks shortcut and prefix");
        app.db.set(L"files", L"1");
        app.buildCatalog();
    }

    void checkWordDeletion() {
        search(L"hello   world  ");
        check(app.query == L"hello   world  ", "preserve whitespace before word deletion");
        key(VK_BACK, MOD_CONTROL);
        check(app.query == L"hello   ", "Ctrl+Backspace removes word and trailing spaces");
        key(VK_BACK, MOD_CONTROL);
        key(VK_BACK, MOD_CONTROL);
        check(app.query.empty() && app.visible, "repeated word deletion stops at empty field");
        type(L"alpha beta gamma");
        SendMessageW(app.edit, EM_SETSEL, 6, 10);
        key(VK_BACK, MOD_CONTROL);
        check(app.query == L"alpha  gamma", "Ctrl+Backspace removes only the selection");
        SendMessageW(app.edit, WM_UNDO, 0, 0);
        check(app.query == L"alpha beta gamma", "native undo restores deleted word");
        key('A', MOD_CONTROL);
        type(L"word 😄");
        key(VK_BACK, MOD_CONTROL);
        check(app.query == L"word ", "delete whole emoji without leaving a surrogate");
        search(L"file: subfolder\\draft.md");
        key(VK_BACK, MOD_CONTROL);
        check(app.query == L"file: subfolder\\draft.", "delete path extension");
        key(VK_BACK, MOD_CONTROL);
        key(VK_BACK, MOD_CONTROL);
        check(app.query == L"file: subfolder\\", "repeated deletion passes punctuation");
        search(L"Timers");
        key('K', MOD_CONTROL);
        type(L"copy link");
        key(VK_BACK, MOD_CONTROL);
        check(app.action >= 0 && app.menuQuery == L"copy " && app.query == L"Timers",
              "word deletion edits actions search without touching launcher");
        key(VK_BACK, MOD_CONTROL);
        key(VK_BACK, MOD_CONTROL);
        check(app.action >= 0 && app.menuQuery.empty(), "empty actions field stays open");
        search(L"");
        key(VK_OEM_COMMA, MOD_CONTROL);
        key(VK_BACK, MOD_CONTROL);
        check(app.screen == Screen::Settings, "empty Ctrl+Backspace never navigates back");
        type(L"background transparency");
        SendMessageW(app.edit, WM_CHAR, 0x7f, 1);
        check(app.query == L"background ", "legacy delete character never enters a query");
    }
    void checkBasics() {
        auto fake = [&](Str title, Str path) {
            Item item(Kind::App, L"app:" + title, title, path, L"Application");
            item.identity = std::make_shared<AppIdentity>(AppIdentity{lower(path), {}});
            app.installed.push_back(item);
            app.buildCatalog();
        };
        fake(L"Spotify", LR"(C:\Fixtures\Spotify.exe)");
        search(L"spoitfy");
        check(app.current() && app.current()->title == L"Spotify", "transposition finds application");
        search(L"spotfy");
        check(app.current() && app.current()->title == L"Spotify", "missing letter finds application");
        key('N', MOD_CONTROL | MOD_SHIFT);
        check(!app.visible && app.testAppAction == AppAction::New &&
                  app.pendingQuery == LR"(C:\Fixtures\Spotify.exe)",
              "new window shortcut targets selected application");
        search(L"Spotify");
        action(L"Run as Administrator");
        check(!app.visible && app.testAppAction == AppAction::Admin,
              "explicit elevation request intercepted before UAC");
        const auto fixturePath = processPath(client);
        check(!fixturePath.empty(), "resolve native fixture path");
        fake(L"Tinycast Fixture", fixturePath);
        auto makeWindow = [&] {
            app.testAppWindow =
                CreateWindowExW(0, L"STATIC", L"Fixture", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 140, 80,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            check(app.testAppWindow != nullptr, "create disposable application window");
        };
        makeWindow();
        search(L"Tinycast Fixture");
        key('K', MOD_CONTROL);
        snapshot(L"app-actions");
        type(L"switch to application");
        key(VK_RETURN);
        check(!app.visible && app.testAppAction == AppAction::Switch && IsWindow(app.testAppWindow),
              "switch to verified window with no second launch");
        search(L"Tinycast Fixture");
        action(L"Force Quit");
        check(app.screen == Screen::ForceQuit && app.query == executable().filename().wstring() &&
                  app.rows.empty() && IsWindow(app.testAppWindow), "app menu filters and excludes Tinycast");
        search(L"Tinycast Fixture");
        action(L"Quit Application");
        check(app.screen == Screen::Confirm && IsWindow(app.testAppWindow), "quit waits for confirmation");
        key(VK_RETURN);
        check(IsWindow(app.testAppWindow), "Enter cancels the quit");
        action(L"Quit Application");
        key(VK_RETURN, MOD_CONTROL);
        check(wait([&] { return !IsWindow(app.testAppWindow); }) && app.testAppAction == AppAction::Quit,
              "normal close on fixture window");
        makeWindow();
        search(L"Tinycast Fixture");
        app.pendingQuery.clear();
        action(L"Restart Application");
        key(VK_RETURN, MOD_CONTROL);
        check(wait([&] { return !app.relaunch && !IsWindow(app.testAppWindow); }) &&
                  app.testAppAction == AppAction::Restart && app.pendingQuery == fixturePath,
              "restart waits for window closure before launch");
        app.testAppWindow = nullptr;
        app.installed.clear();
        app.buildCatalog();
        search(L"gh Tinycast UI");
        key(VK_RETURN);
        check(!app.visible && app.pendingQuery == L"https://github.com/search?q=Tinycast%20UI",
              "GitHub shortcut");
        search(L"yt café");
        key(VK_RETURN, MOD_CONTROL);
        check(app.readClipboard() == L"https://www.youtube.com/results?search_query=caf%C3%A9",
              "copy YouTube shortcut URL");
        search(L"g C++");
        key(VK_RETURN);
        check(app.pendingQuery == L"https://www.google.com/search?q=C%2B%2B", "Google shortcut");
        search(L"draft");
        key(VK_UP, MOD_ALT);
        check(app.query == L"g C++", "recall last submitted query");
        key(VK_UP, MOD_ALT);
        check(app.query == L"yt café", "recall earlier query");
        key(VK_DOWN, MOD_ALT);
        key(VK_DOWN, MOD_ALT);
        check(app.query == L"draft", "restore the current draft");
        action(L"Clear Recent Searches");
        check(app.recentSearches.empty(), "clear session search history");
        auto custom = guid();
        check(app.saveItem(Kind::Link, custom, L"Custom Search", L"https://example.org/{query}") &&
                  app.db.exec("INSERT INTO ranking(id,alias) VALUES(?,'g')", {custom}),
              "store custom search alias");
        app.refresh();
        search(L"g My Docs");
        key(VK_RETURN);
        check(app.pendingQuery == L"https://example.org/My%20Docs",
              "custom alias overrides built-in shortcut");
        app.db.exec("DELETE FROM items WHERE id=?", {custom});
        app.db.exec("DELETE FROM ranking WHERE id=?", {custom});
        app.refresh();

        search(L"remind me in 30m to Call Sam");
        key(VK_RETURN);
        check(app.screen == Screen::Timers && app.current() && app.current()->title == L"Call Sam",
              "create reminder in palette");
        snapshot(L"timers");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm, "timer cancellation is confirmed");
        key(VK_RETURN, MOD_CONTROL);
        check(app.screen == Screen::Timers && app.rows.empty(), "cancel active timer");
        search(L"timer 1s Tea");
        key(VK_RETURN);
        check(wait([&] { return app.notice.find(L"Tea") != Str::npos && app.rows.empty(); }),
              "real one-second timer fires once through Windows event loop");
        search(L"timer 15m Focus");
        key(VK_RETURN);
        check(app.db.scalar("SELECT count(*) FROM alarms") == L"1", "persist one timer");

        check(app.history.insert(0, L"mIXed Sample  https://example.org/test."),
              "create mixed case history entry");
        search(L"Clipboard History");
        key(VK_RETURN);
        type(L"mIXed Sample");
        check(app.current() && app.current()->kind == Kind::Text, "select clip for conversion");
        app.target = client;
        SetWindowTextW(client, L"");
        action(L"Extract Links and Paste");
        check(wait([&] { return textOf(client) == L"https://example.org/test"; }),
              "paste transformed clip into native edit");
        search(L"Clipboard History");
        key(VK_RETURN);
        type(L"mIXed Sample");
        action(L"Save as Snippet");
        check(app.screen == Screen::Prompt, "clip can become a named snippet");
        type(L"Clip sample");
        key(VK_RETURN);
        check(app.editors.size() == 1, "review clip in snippet editor");
        auto w = *app.editors.begin();
        auto body = FindWindowExW(w, nullptr, L"RICHEDIT50W", nullptr);
        if (!body) body = FindWindowExW(w, nullptr, L"EDIT", nullptr);
        check(body && textOf(body) == L"mIXed Sample  https://example.org/test.",
              "preserve original clip in prefilled editor");
        key('S', MOD_CONTROL, body);
        if (IsWindow(w)) key(VK_ESCAPE, 0, body);
        check(app.db.scalar("SELECT body FROM items WHERE title='Clip sample'") ==
                  L"mIXed Sample  https://example.org/test.",
              "save new snippet without changing source clip");
        auto setting = [&](const Str& label) {
            search(L"");
            key(VK_OEM_COMMA, MOD_CONTROL);
            type(label);
            check(app.current() && app.current()->title == label, "find visual preference");
            key(VK_RETURN);
        };
        setting(L"Accent color");
        check(app.highlight == Theme::purple && app.canvas->highlight == Theme::purple,
              "apply accent to live canvas");
        setting(L"Background transparency");
        check(app.transparency == 10 && app.canvas->transparency == 10, "apply transparent backdrop");
        setting(L"Opening animation");
        check(app.animations, "toggle animation");
        search(L"timer");
        check(!app.animationStart && app.canvas->opacity == 255, "typing immediately finishes fade");
        setting(L"Window mode");
        search(L"");
        check(app.compact && app.collapsed(), "compact launcher");
        type(L"notepad");
        check(!app.collapsed() && app.panelHeight == Theme::height, "compact palette expands on input");
        setting(L"Remember recent searches");
        check(!app.rememberSearches && app.recentSearches.empty(), "disable and erase session history");
        setting(L"Window mode");
        setting(L"Opening animation");
        setting(L"Remember recent searches");
        search(L"");
        key(VK_OEM_COMMA, MOD_CONTROL);
        snapshot(L"appearance");
        check(displaySettings(app.db).find(L"Violet") != Str::npos,
              "appearance preferences included in settings mirror");
    }

    void previewChecks() {
        auto word = app.folder / L"Review.docx";
        auto pdf = app.folder / L"Review.pdf";
        auto photo = app.folder / L"Preview.png";
        auto note = app.folder / L"Today.md";
        {
            ComPtr<IOpcFactory> factory;
            ComPtr<IStream> packageFile, xml;
            ComPtr<IOpcPackage> package;
            ComPtr<IOpcPartSet> parts;
            ComPtr<IOpcPartUri> uri;
            ComPtr<IOpcPart> part;
            const char doc[] =
                R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body><w:p><w:r><w:t>Project notes</w:t></w:r></w:p></w:body></w:document>)";
            check(SUCCEEDED(CoCreateInstance(__uuidof(OpcFactory), nullptr, CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(&factory))) &&
                      SUCCEEDED(SHCreateStreamOnFileEx(word.c_str(),
                                                       STGM_WRITE | STGM_CREATE | STGM_SHARE_EXCLUSIVE, 0,
                                                       TRUE, nullptr, &packageFile)) &&
                      SUCCEEDED(factory->CreatePackage(&package)) && SUCCEEDED(package->GetPartSet(&parts)) &&
                      SUCCEEDED(factory->CreatePartUri(L"/word/document.xml", &uri)) &&
                      SUCCEEDED(parts->CreatePart(
                          uri.Get(),
                          L"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml",
                          OPC_COMPRESSION_NORMAL, &part)) &&
                      SUCCEEDED(part->GetContentStream(&xml)) &&
                      SUCCEEDED(xml->Write(doc, sizeof doc - 1, nullptr)) &&
                      SUCCEEDED(
                          factory->WritePackageToStream(package.Get(), OPC_WRITE_DEFAULT, packageFile.Get())),
                  "write minimal Word document through Windows packaging API");
        }
        std::string data = "%PDF-1.4\n";
        std::string table = "xref\n0 5\n0000000000 65535 f \n";
        int n = 0;
        for (auto obj :
             {"<</Type /Catalog /Pages 2 0 R>>", "<</Type /Pages /Count 1 /Kids [3 0 R]>>",
              "<</Type /Page /Parent 2 0 R /MediaBox [0 0 300 200] /Contents 4 0 R /Resources <<>>>>",
              "<</Length 27>>\nstream\n0 0 1 rg 15 15 200 100 re f\nendstream"}) {
            char pos[40]{};
            sprintf_s(pos, "%010u 00000 n \n", unsigned(data.size()));
            table += pos;
            data += std::to_string(++n) + " 0 obj\n" + obj + "\nendobj\n";
        }
        data += table + "trailer\n<</Root 1 0 R /Size 5>>\nstartxref\n" + std::to_string(data.size()) +
                "\n%%EOF\n";
        check(writeFile(pdf, wide(data)) && writeFile(note, L"Planning notes\n\n" + Str(24000, L'a')),
              "create PDF and long text previews");
        search(L"");
        check(app.canvas->save(photo), "create preview image from the private palette");
        auto selectFile = [&](const fs::path& file) {
            search(L"");
            SetWindowTextW(app.edit, file.c_str());
            check(wait([&] { return app.current() && app.current()->value == file.wstring(); }),
                  "resolve preview fixture");
            check(app.current()->kind == Kind::File && app.consumed(VK_SPACE, false, false, false),
                  "file rows handle Space in the launcher");
            key(VK_SPACE);
            check(app.looking && wait([&] { return !app.lookJob.valid(); }, 8000),
                  "finish background Quick Look");
        };
        selectFile(note);
        check(app.look.text.find(L"Planning notes") == 0 && app.look.text.size() <= 16385 &&
                  app.previewMax > 0,
              "bound text preview and enable scrolling");
        key(VK_NEXT);
        check(app.previewScroll > 0, "page through Quick Look");
        key(VK_ESCAPE);
        check(!app.looking && app.query == note.wstring() && app.look.text.empty(),
              "close preview without clearing query");
        selectFile(photo);
        check(app.look.image.width > 0 && app.look.image.width <= 1100, "scale PNG with native decoder");
        snapshot(L"quick-look");
        key(VK_SPACE);
        check(!app.looking && app.look.image.pixels.empty(), "release pixels on Space");
        selectFile(pdf);
        check(app.look.image.width > 0 && app.look.info.find(L"1 / 1") != Str::npos,
              "render PDF first page without a viewer");
        auto& page = app.look.image;
        auto middle = page.pixels[size_t(page.height / 2) * page.width + page.width / 2];
        check((middle & 0x00ffffff) == 0x000000ff && (page.pixels.front() & 0x00ffffff) == 0x00ffffff,
              "PDF preview renders the blue rectangle on a white page");
        selectFile(word);
        check(app.look.text.find(L"Project notes") == 0, "read Word text without opening Office");
        search(L"file: Project");
        check(wait([&] { return app.current() && app.current()->kind == Kind::File; }),
              "find two preview results");
        key(VK_SPACE);
        key(VK_DOWN);
        check(wait([&] { return !app.lookJob.valid() && app.look.text == L"final"; }),
              "ignore stale preview when moving selection");
        key(VK_SPACE);
        check(!app.looking && app.query == L"file: Project",
              "Space closes preview and leaves search unchanged");
        key(VK_SPACE);
        check(app.looking && app.query == L"file: Project",
              "Space reopens selected preview without editing search");
        type(L"Brief");
        check(!app.looking && app.query == L"file: Project Brief",
              "keep the space when continuing a multi-word file search");
        search(L"");
        check(!app.lookJob.valid() || wait([&] { return !app.lookJob.valid(); }),
              "release worker after hiding");
    }

    void systemChecks() {
        struct Example {
            const wchar_t* query;
            Control control;
            int value;
            const char* label;
        };
        const Example examples[] = {
            {L"sleep", Control::Suspend, 0, "Sleep selects standby, not hibernation"},
            {L"hibernate", Control::Suspend, 1, "Hibernate selects S4"},
            {L"Sleep Displays", Control::Monitor, 0, "turn off only displays"},
            {L"lock screen", Control::Lock, 0, "lock workstation"},
            {L"Show Screen Saver", Control::ScreenSaver, 0, "start screen saver"},
            {L"reboot", Control::Session, EWX_REBOOT, "reboot alias and restart confirmation"},
            {L"shutdown", Control::Session, EWX_POWEROFF, "shutdown without a space"},
            {L"log out", Control::Session, EWX_LOGOFF, "log out maps to sign out"},
            {L"Toggle Sound Mute", Control::Mute, 0, "output mute"},
            {L"Toggle Microphone Mute", Control::Mute, 1, "microphone mute"},
            {L"Volume Up", Control::VolumeStep, 1, "increase endpoint volume"},
            {L"Volume Down", Control::VolumeStep, -1, "decrease endpoint volume"},
            {L"Set Volume to 25%", Control::Volume, 25, "volume preset"},
            {L"play or pause", Control::Media, VK_MEDIA_PLAY_PAUSE, "play or pause"},
            {L"Next Track", Control::Media, VK_MEDIA_NEXT_TRACK, "next media track"},
            {L"Previous Track", Control::Media, VK_MEDIA_PREV_TRACK, "previous media track"},
            {L"show desktop", Control::Desktop, 0, "desktop toggle"},
            {L"take screenshot", Control::Screenshot, 0, "screen capture shortcut"}};
        log << "System actions use a test receiver. Device state is unchanged." << std::endl;
        for (auto& item : examples) {
            app.testSystem.reset();
            search(item.query);
            check(app.current() && app.current()->kind == Kind::System && app.current()->value.empty(),
                  "system result ranked first");
            if (item.control == Control::Suspend && item.value == 0) snapshot(L"sleep");
            if (item.control == Control::Suspend && item.value == 1)
                click(Click::Run, 0);
            else
                key(VK_RETURN);
            if (item.control == Control::Session) {
                check(app.screen == Screen::Confirm && !app.testSystem, "wait for explicit confirmation");
                key(VK_RETURN);
                check(!app.testSystem && app.screen == Screen::Home, "plain Enter cancels session action");
                key(VK_RETURN);
                key(VK_RETURN, MOD_CONTROL);
            }
            check(!app.visible && app.testSystem && app.testSystem->control == item.control &&
                      app.testSystem->value == item.value,
                  item.label);
        }
        app.testSystem.reset();
        search(L"Set Volume");
        key(VK_RETURN);
        check(app.screen == Screen::Prompt, "prompt for volume");
        type(L"101");
        key(VK_RETURN);
        check(!app.testSystem && app.visible, "reject invalid volume");
        search(L"Set Volume");
        key(VK_RETURN);
        type(L"42%");
        key(VK_RETURN);
        check(app.testSystem && app.testSystem->control == Control::Volume && app.testSystem->value == 42,
              "parse volume percentage");
    }
    void idleSample() {
        auto cpu = [] {
            FILETIME start{}, end{}, kernel{}, user{};
            GetProcessTimes(GetCurrentProcess(), &start, &end, &kernel, &user);
            auto ticks = [](FILETIME f) { return (uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
            return ticks(kernel) + ticks(user);
        };
        auto begin = GetTickCount64();
        auto before = cpu();
        auto initialCaret = app.caret;
        int transitions = 0;
        auto countBlinks = [&] {
            if (initialCaret != app.caret) {
                ++transitions;
                initialCaret = app.caret;
            }
            return GetTickCount64() - begin >= 6000;
        };
        wait(countBlinks, 7500);
        double milliseconds = double(GetTickCount64() - begin);
        double consumedMs = double(cpu() - before) / 10000;
        PROCESS_MEMORY_COUNTERS_EX counters{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof counters);
        log << "Visible idle " << milliseconds << " ms, process CPU " << consumedMs << " ms, "
            << 100 * consumedMs / milliseconds << "% of one logical processor, working set "
            << counters.WorkingSetSize / 1024 << " KiB, private commit " << counters.PrivateUsage / 1024
            << " KiB, caret transitions " << transitions << std::endl;
        check(app.visible && app.canvas && transitions > 0, "native caret timer runs on visible launcher");
    }
    void run() {
        toggle();
        check(IsWindowVisible(app.hwnd) && app.visible && app.target == client,
              "hotkey message presents layered palette");
        app.start({});
        check(app.screen == Screen::Welcome && app.setupPage == 0, "first launch shows setup");
        check(textOf(app.hwnd) ==
                  (app.activeChord ? L"Tinycast (" + keyName(app.activeChord) + L")" : L"Tinycast"),
              "window title reflects registered shortcut");
        log << "Launcher shortcut on test desktop " << utf8(keyName(app.activeChord)) << std::endl;
        snapshot(L"welcome");
        key(VK_RETURN);
        key(VK_RETURN);
        key(VK_LEFT);
        check(app.setupPage == 1, "back through setup");
        click(Click::Setup, 2);
        app.start({});
        check(app.screen == Screen::Home, "skip setup and remember completion");
        idleSample();
        type(L"test");
        key(VK_LEFT);
        {
            DWORD a = 0, b = 0;
            SendMessageW(app.edit, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
            check(a == 3 && b == 3 && app.canvas && app.canvas->hitText(app.canvas->caretX) == 3,
                  "left arrow immediately moves the drawn caret");
        }
        key(VK_ESCAPE);
        click(Click::Menu, 0);
        click(Click::Option, 0);
        check(app.screen == Screen::Settings, "open settings by mouse");
        type(L"window mode");
        click(Click::Select, 0);
        key(VK_ESCAPE);
        key(VK_ESCAPE);
        check(app.collapsed(), "compact mode collapses to bar");
        key(VK_DOWN);
        check(!app.collapsed(), "arrow key expands compact launcher");
        key(VK_OEM_COMMA, MOD_CONTROL);
        type(L"window mode");
        key(VK_RETURN);
        key(VK_ESCAPE);
        key(VK_ESCAPE);
        type(L"clipboard");
        key(VK_RETURN);
        check(app.screen == Screen::Clipboard && app.rows.empty(), "enter clipboard history");
        app.testClipboard = L"First copy";
        PostMessageW(app.hwnd, WM_CLIPBOARDUPDATE, 0, 0);
        check(wait([&] { return app.preview == L"First copy"; }), "live clipboard notification refresh");
        key('P', MOD_CONTROL);
        check(app.current() && app.current()->value == L"1", "pin entry from keyboard");
        app.testClipboard = L"Second copy";
        PostMessageW(app.hwnd, WM_CLIPBOARDUPDATE, 0, 0);
        check(wait([&] { return app.rows.size() == 2; }), "second copy arrives while history open");
        type(L"second");
        check(app.rows.size() == 1 && app.preview == L"Second copy", "filter live history and preview");
        key(VK_RETURN);
        check(wait([&] { return textOf(client) == L"Second copy"; }),
              "paste into second native text control");
        toggle();
        type(L"100*2");
        key(VK_RETURN);
        check(!app.visible && app.readClipboard() == L"200", "calculate and copy answer");
        checkWordDeletion();
        search(L"Clipboard History");
        key(VK_RETURN);
        Str longText;
        for (int i = 1; i <= 180; ++i) longText += L"Preview line " + to_wstring(i) + L"\n";
        app.testClipboard = longText;
        PostMessageW(app.hwnd, WM_CLIPBOARDUPDATE, 0, 0);
        check(wait([&] {
                  return app.history.db.scalar("SELECT count(*) FROM clips WHERE body=?", {longText}) == L"1";
              }),
              "capture long clipboard example");
        type(L"Preview line");
        check(app.previewMax > 0 && app.previewScroll == 0, "long preview has its own scroll area");
        key(VK_NEXT, MOD_CONTROL);
        check(app.previewScroll > 0 && app.offset == 0, "page through preview without moving results");
        POINT point{int((Theme::shadow + 420) * app.scale), int((Theme::shadow + 145) * app.scale)};
        ClientToScreen(app.hwnd, &point);
        auto previous = app.previewScroll;
        SendMessageW(app.hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), MAKELPARAM(point.x, point.y));
        check(app.previewScroll > previous && app.offset == 0, "wheel scroll follows pointer into preview");
        key(VK_END, MOD_CONTROL);
        check(app.previewScroll == app.previewMax && app.preview == longText,
              "jump to end of preview beyond 2048 characters");
        snapshot(L"preview");
        key(VK_ESCAPE);
        check(app.previewScroll == 0, "reset preview on selection change");
        key(VK_ESCAPE, MOD_CONTROL);
        check(!app.previewBlock.layout && app.preview.empty(), "release preview layout on dismissal");
        auto before = bounds(client);
        search(L"Left Half");
        key(VK_RETURN);
        auto areaBox = area(MonitorFromWindow(client, MONITOR_DEFAULTTONEAREST));
        check(wait([&] { return abs(bounds(client).w - areaBox.w / 2) < 24; }),
              "snap second window to left half");
        toggle();
        app.windowAction(25);
        check(wait([&] { return abs(bounds(client).w - before.w) < 20; }), "restore previous window size");
        search(L"4*5");
        key(VK_RETURN, MOD_CONTROL);
        type(L"+3");
        check(app.current() && app.current()->value == L"23", "chain an answer");
        key(VK_ESCAPE);
        check(app.visible && app.query.empty(), "Escape clears search");
        type(L"clipboard");
        key('K', MOD_CONTROL);
        type(L"alias");
        check(app.actions.size() == 1, "search actions");
        key(VK_ESCAPE);
        check(app.action == 0 && app.menuQuery.empty(), "clear action filter first");
        type(L"set alias");
        key(VK_RETURN);
        type(L"cbx");
        key(VK_RETURN);
        search(L"cbx");
        check(app.current() && app.current()->id == L"clipboard-history", "save and resolve alias");
        key('P', MOD_CONTROL);
        search(L"calculator history");
        key('P', MOD_CONTROL);
        key(VK_ESCAPE);
        key(VK_DOWN);
        key(VK_UP, MOD_CONTROL | MOD_SHIFT);
        check(app.current() && app.current()->id == L"calculator-history" && app.selected == 0,
              "reorder pinned commands");
        key('2', MOD_CONTROL);
        check(app.screen == Screen::Clipboard, "execute favorite by slot");
        action(L"clear unpinned");
        key(VK_RETURN);
        check(app.rows.size() == 3, "confirmation defaults to cancel");
        action(L"clear unpinned");
        key(VK_RETURN, MOD_CONTROL);
        check(app.rows.size() == 1 && app.current()->value == L"1", "confirm clear keeping pins");
        key(VK_TAB);
        check(app.screen == Screen::Home && app.backStack.empty(), "Tab completes navigation ring");
        key(VK_OEM_COMMA, MOD_CONTROL);
        type(L"Quick AI");
        key(VK_RETURN);
        check(!app.available(L"ai-chat"), "feature switch removes disabled commands");
        search(L"First");
        key(VK_TAB);
        check(app.screen == Screen::Clipboard && app.query == L"First",
              "Tab skips disabled AI carrying query");
        key(VK_ESCAPE);
        key(VK_ESCAPE);
        check(app.screen == Screen::Home && app.query == L"First", "Escape restores previous search");
        search(L"Manage Widgets");
        key(VK_RETURN);
        check(app.screen == Screen::Widgets && app.rows.size() >= 10, "widget gallery opens");
        key(VK_RETURN);
        type(L"memory");
        key(VK_RETURN);
        check(app.widgets && app.cards.back() == L"memory", "replace a widget");
        search(L"");
        key(VK_UP);
        key(VK_RIGHT);
        check(app.widget == 1, "keyboard widget navigation");
        snapshot(L"widgets");
        auto card = app.cards[1];
        action(L"move left");
        check(app.widget == 0 && app.cards[0] == card, "move selected card with widget actions");
        search(L"Emoji & Symbols");
        action(L"assign shortcut");
        check(app.screen == Screen::Record, "record global shortcut");
        key(VK_F23, MOD_CONTROL | MOD_ALT);
        check(app.hotkeys.size() == 1 && app.hotkeys.begin()->second == L"search-emoji",
              "register per-command shortcut");
        search(L"Search Files");
        action(L"assign shortcut");
        key(VK_F23, MOD_CONTROL | MOD_ALT);
        check(app.screen == Screen::Record && app.notice.find(L"in use") != Str::npos,
              "detect duplicate shortcut");
        key(VK_ESCAPE);
        key(VK_ESCAPE, MOD_CONTROL);
        PostMessageW(app.hwnd, WM_HOTKEY, app.hotkeys.begin()->first,
                     MAKELPARAM(MOD_CONTROL | MOD_ALT, VK_F23));
        drain();
        check(app.screen == Screen::Emoji && app.rows.size() == 2136,
              "registered emoji command opens catalog");
        type(L"thumbs up");
        key('P', MOD_CONTROL);
        check(app.current() && app.rank(app.current()->id).favorite, "pin emoji");
        key(VK_ESCAPE);
        check(app.current() && app.current()->title == L"thumbs up", "emoji pin precedes categories");
        key(VK_OEM_COMMA, MOD_CONTROL);
        type(L"emoji skin tone");
        key(VK_RETURN);
        key(VK_ESCAPE);
        key(VK_ESCAPE);
        check(app.current() && app.current()->value == L"👍🏻", "skin tone keeps pinned identity");
        key(VK_RETURN, MOD_CONTROL);
        check(app.readClipboard() == L"👍🏻", "copy toned emoji");
        search(L"Emoji & Symbols");
        action(L"Assign shortcut");
        key(VK_BACK);
        check(app.hotkeys.empty(), "unregister shortcut");
        search(L"search files");
        key(VK_RETURN);
        type(L"lazywatch");
        check(wait([&] { return !app.pendingFiles && !app.fileJob.valid(); }) && app.rows.empty(),
              "first asynchronous file search");
        auto path = app.folder / L"lazywatch.md";
        check(writeFile(path, L"example"), "create watched file");
        check(wait([&] { return app.current() && app.current()->value == path.wstring(); }),
              "watcher refreshes matching files");
        fs::remove(path);
        check(wait([&] { return !app.current(); }), "watcher removes deleted files");
        create(L"Create Snippet", L"Signoff", L"Regards");
        create(L"Create Snippet", L"Letter",
               L"{argument name=\"Name\"} {snippet:Signoff} {argument options=\"blue, red\"}{cursor}!");
        SetWindowTextW(client, L"");
        search(L"Letter");
        key(VK_RETURN);
        type(L"Kim");
        key(VK_RETURN);
        check(app.options.size() == 2 && app.query == L"blue", "nested snippet prompts with choices");
        key(VK_DOWN);
        key(VK_RETURN);
        check(wait([&] { return textOf(client) == L"Kim Regards red!"; }), "paste expanded snippet");
        DWORD caretPos = 0;
        SendMessageW(client, EM_GETSEL, reinterpret_cast<WPARAM>(&caretPos), 0);
        check(caretPos == 15, "snippet insertion point");
        search(L"Signoff");
        action(L"Set Expansion Keyword");
        type(L"!bye");
        key(VK_RETURN);
        check(app.db.scalar("SELECT word FROM triggers") == L"!bye", "save expansion keyword");
        key(VK_ESCAPE, MOD_CONTROL);
        app.db.set(L"expansion", L"1");
        app.configureExpansion();
        SetWindowTextW(client, L"Hello !bye");
        SendMessageW(client, EM_SETSEL, 10, 10);
        app.expandKeyword(client);
        check(textOf(client) == L"Hello Regards", "replace opt-in keyword in native text field");
        auto protectedField = CreateWindowExW(0, L"EDIT", L"!bye", WS_CHILD | ES_PASSWORD, 0, 0, 20, 20,
                                              client, nullptr, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(protectedField, EM_SETSEL, 4, 4);
        app.expandKeyword(protectedField);
        check(protectedField && textOf(protectedField) == L"!bye", "skip protected field");
        DestroyWindow(protectedField);
        app.db.set(L"expansion", L"0");
        app.configureExpansion();
        create(L"Create Quicklink", L"Lookup", L"https://example.org/?q={query}");
        search(L"Lookup");
        key(VK_RETURN);
        type(L"a & b");
        key(VK_RETURN);
        check(app.pendingQuery == L"https://example.org/?q=a%20%26%20b",
              "encode quicklink argument at browser boundary");
        create(L"Create Note", L"Journal", L"Remember this");
        check(readFile(app.folder / L"Notes" / L"Journal.md") == L"Remember this", "persist Markdown note");
        search(L"Search Notes");
        key(VK_RETURN);
        key(VK_RETURN);
        check(!app.editors.empty(), "reopen note for editing");
        auto note = *app.editors.begin();
        auto noteBody = FindWindowExW(note, nullptr, L"RICHEDIT50W", nullptr);
        key('F', MOD_CONTROL, noteBody);
        type(L"this", GetDlgItem(note, 2));
        DWORD a = 0, b = 0;
        SendMessageW(noteBody, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
        check(a == 9 && b == 13, "find and select text in note");
        key(VK_ESCAPE, 0, GetDlgItem(note, 2));
        key('B', MOD_CONTROL, noteBody);
        key('S', MOD_CONTROL, noteBody);
        check(readFile(app.folder / L"Notes" / L"Journal.md") == L"Remember **this**",
              "apply Markdown formatting");
        key('B', MOD_CONTROL, noteBody);
        key(VK_ESCAPE, 0, noteBody);
        check(readFile(app.folder / L"Notes" / L"Journal.md") == L"Remember this",
              "toggle formatting and autosave");
        search(L"Search Notes");
        key(VK_RETURN);
        action(L"rename");
        type(L"Diary");
        key(VK_RETURN);
        check(app.current() && app.current()->id == L"Diary.md", "rename note");
        key(VK_DELETE, MOD_CONTROL);
        check(app.rows.empty(), "trash note");
        action(L"recently deleted");
        key(VK_RETURN);
        check(fs::exists(app.folder / L"Notes" / L"Diary.md"), "restore deleted note");
        search(L"");
        const Str link = L"tinycast://search?fallbackText=12%2B8";
        app.start(link);
        check(app.screen == Screen::Confirm, "link requires consent");
        snapshot(L"consent");
        app.start(L"tinycast://search?fallbackText=99");
        key(VK_RETURN, MOD_CONTROL | MOD_SHIFT);
        check(app.query == L"12+8" && app.current() && app.current()->value == L"20",
              "pending consent cannot be replaced");
        key(VK_ESCAPE);
        app.start(link);
        check(app.screen == Screen::Home && app.query == L"12+8", "remember exact approved input");
        app.start(L"tinycast://search?fallbackText=99");
        check(app.screen == Screen::Confirm, "different input requires new consent");
        key(VK_RETURN);
        check(app.query == L"12+8", "cancel link without losing state");
        search(L"Define Word");
        key(VK_RETURN);
        type(L"apple");
        check(wait([&] { return app.current() && app.current()->kind == Kind::Definition; }),
              "offline dictionary responds");
        check(lower(app.preview).find(L"fruit") != Str::npos, "show WordNet definition");
        snapshot(L"dictionary");
        key(VK_RETURN);
        check(lower(app.readClipboard()).find(L"fruit") != Str::npos, "copy dictionary sense");
        auto calendar = app.folder / L"meetings.ics";
        auto data = L"BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nDTSTART:" +
                    when(L"%Y%m%dT%H%M%S", time(nullptr) + 86400) +
                    L"\r\nRRULE:FREQ=WEEKLY;COUNT=3\r\nSUMMARY:Weekly\r\n  "
                    L"review\r\nLOCATION:https://example.org/room\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        check(writeFile(calendar, data), "write calendar fixture");
        app.db.set(L"calendarFile", calendar.wstring());
        app.readAgenda();
        check(wait([&] { return app.agenda.size() == 3; }), "load weekly calendar series on worker");
        search(L"My Schedule");
        key(VK_RETURN);
        type(L"weekly review");
        check(app.rows.size() == 3, "find unfolded calendar title");
        search(L"Join Next Meeting");
        key(VK_RETURN);
        check(app.pendingQuery == L"https://example.org/room", "route next meeting to browser boundary");
        ChatFixture service;
        auto url = service.start();
        check(!url.empty(), "start loopback chat provider");
        app.db.set(L"endpoint", url);
        app.db.set(L"model", L"fixture");
        app.db.set(L"ai", L"1");
        app.refresh();
        search(L"widget question");
        key(VK_TAB);
        check(wait([&] { return app.aiResponse == L"Hello"; }), "receive partial streamed reply");
        check(wait([&] { return !app.aiJob.valid(); }) && app.aiResponse == L"Hello✓",
              "decode split UTF-8 event stream");
        snapshot(L"chat");
        check(service.server.get(), "send prompt and stream flag without credentials");
        search(L"AI Chat History");
        key(VK_RETURN);
        key(VK_RETURN);
        check(app.screen == Screen::Chat && !app.transcript.empty() &&
                  app.transcript.front().body == L"widget question" && app.aiResponse == L"Hello✓",
              "reopen saved conversation");
        auto reopened = app.chat;
        check(app.db.exec("INSERT INTO messages VALUES(?,'user',?)",
                          {reopened, L"Quoted Assistant\n and a final question"}),
              "record unanswered message");
        search(L"AI Chat History");
        key(VK_RETURN);
        key(VK_RETURN);
        check(app.screen == Screen::Chat && app.transcript.size() == 3 && app.transcript.back().user &&
                  app.transcript[1].body == L"Hello✓" && app.aiResponse.empty(),
              "reopen chat without discarding unanswered question");
        app.setAnswer(L"Beginning\n" + longText);
        app.draw();
        check(app.content > 356 && app.offset > 0, "chat follows newest message");
        key(VK_HOME, MOD_CONTROL);
        check(app.offset == 0, "scroll chat to beginning");
        app.setAnswer(longText + L"more text");
        app.draw();
        check(app.offset == 0, "streamed text keeps the reader's scroll position");
        key(VK_END, MOD_CONTROL);
        check(app.offset > 0, "return to newest chat message");
        search(L"Create Quick Action");
        key(VK_RETURN);
        key(VK_RETURN);
        check(app.screen == Screen::Confirm, "selected-text permission prompt");
        key(VK_RETURN, MOD_CONTROL);
        create(L"Create Quick Action", L"Polish Draft", L"Rewrite for clarity");
        search(L"Polish Draft");
        app.selection = L"Draft text";
        key(VK_RETURN);
        check(app.screen == Screen::Chat && app.query.find(L"Rewrite for clarity") != Str::npos &&
                  app.query.find(L"Draft text") != Str::npos && !app.aiJob.valid(),
              "preview custom action without sending selection");
        app.db.set(L"scripts", L"1");
        app.refresh();
        create(L"Create Custom Command", L"Print Value", L"echo !TC_ARG1!");
        search(L"Print Value");
        key(VK_RETURN);
        check(app.screen == Screen::Prompt, "custom command argument prompt");
        type(L"A & B");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm && app.prompt.find(L"!TC_ARG1!") != Str::npos &&
                  app.prompt.find(L"A & B") == Str::npos,
              "command text remains separate from argument");
        key(VK_RETURN);
        check(app.screen == Screen::Home && app.visible, "decline custom command");
        search(L"");
        key(VK_OEM_COMMA, MOD_CONTROL);
        type(L"settings.json");
        key(VK_RETURN);
        check(app.screen == Screen::Confirm, "settings mirror requires consent");
        key(VK_RETURN, MOD_CONTROL);
        auto mirrorFile = app.folder / L"Preferences" / L"settings.json";
        check(wait([&] { return fs::exists(mirrorFile) && !app.mirrorJob.valid(); }),
              "create opt-in preference file");
        auto external = Str(L"{ \"theme\":\"Light\", \"expansion\":\"1\", \"columns\":\"8\" }");
        check(writeFile(mirrorFile, external), "edit preference file");
        check(wait([&] { return app.light && app.columns == 8; }) && !app.enabled(L"expansion", false),
              "live reload skips capability grants");
        check(readFile(mirrorFile) == external, "preserve external formatting");
        key(VK_ESCAPE);
        type(L"appearance");
        key(VK_RETURN);
        check(wait([&] { return readFile(mirrorFile).find(L"System") != Str::npos; }),
              "persist appearance changes");
        check(writeFile(mirrorFile, L"{broken"), "edit malformed JSON");
        check(wait([&] { return app.notice.find(L"Invalid settings") != Str::npos; }) && app.columns == 8,
              "bad JSON preserves current values");
        key(VK_ESCAPE);
        type(L"settings.json");
        key(VK_RETURN);
        check(!app.mirror && !app.enabled(L"settingsFile", false), "stop mirror and preserve file");
        launchChecks();
        previewChecks();
        checkBasics();
        dailyTools();
        forceQuitChecks();
        integrations();
        systemChecks();
        search(L"100*2");
        key(VK_RETURN);
    }
};
}

int desktopSuite() {
    auto dir = executable().parent_path();
    std::ofstream log(dir / L"e2e.txt");
    Desktop desktop;
    if (!desktop.open()) {
        log << "Could not isolate test desktop and clipboard, error " << GetLastError() << std::endl;
        return 1;
    }
    log << "Private desktop, simulated clipboard and hotkey messages" << std::endl;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    auto root = fs::temp_directory_path() / (L"scenario-" + guid());
    int passed = 0, result = 1;
    bool owned = false;
    try {
        if (!fs::create_directory(root)) throw std::runtime_error("scratch folder");
        owned = true;
        {
            Session session(log, passed);
            session.open(root);
            session.run();
        }
        {
            Session session(log, passed);
            session.open(root);
            session.toggle();
            session.check(session.app.recentSearches.empty() &&
                              session.app.db.scalar("SELECT label FROM alarms") == L"Focus",
                          "timer survives restart and search history stays local to session");
            session.type(L"calculator history");
            session.key(VK_RETURN);
            session.check(session.app.current() && session.app.current()->value == L"200",
                          "calculator survives reopening databases");
            session.check(session.app.history.db.scalar("SELECT count(*) FROM clips WHERE pin=1") == L"1",
                          "pinned clipboard entry persists");
        }
        result = 0;
    } catch (const std::exception& err) {
        log << "FAIL  " << err.what() << " (" << GetLastError() << ")" << std::endl;
    }
    std::error_code ec;
    if (owned) fs::remove_all(root, ec);
    if (ec) {
        log << "Scratch cleanup failed " << ec.value() << std::endl;
        result = 1;
    }
    CoUninitialize();
    log << passed << " desktop checks passed" << std::endl;
    return result;
}
}
