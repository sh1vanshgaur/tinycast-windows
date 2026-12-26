#include "core.h"
#include <wincred.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
constexpr auto version = L"2025-06-18";
Str bearer(const Str& id) {
    PCREDENTIALW c = nullptr;
    Str result;
    if (CredReadW((L"Tinycast.Windows/MCP/" + id).c_str(), CRED_TYPE_GENERIC, 0, &c)) {
        result.assign(reinterpret_cast<wchar_t*>(c->CredentialBlob), c->CredentialBlobSize / 2);
        CredFree(c);
    }
    return result;
}
bool saveBearer(const Str& id, Str value) {
    Str key = L"Tinycast.Windows/MCP/" + id;
    if (value.empty())
        return CredDeleteW(key.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    if (value.size() * 2 > CRED_MAX_CREDENTIAL_BLOB_SIZE || value.find_first_of(L"\r\n") != Str::npos)
        return false;
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = key.data();
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    c.CredentialBlobSize = DWORD(value.size() * 2);
    c.CredentialBlob = reinterpret_cast<BYTE*>(value.data());
    return CredWriteW(&c, 0) != FALSE;
}
bool approved(Reply& state, HWND w, const Str& server, const Str& label, const Str& data) {
    if (data.size() > 8192 || state.cancelled) return false;
    auto approval = std::make_shared<ToolApproval>();
    approval->server = server;
    approval->name = label;
    approval->args = data;
    std::atomic_store(&state.approval, approval);
    if (!PostMessageW(w, toolEvent, 0, 0)) return false;
    std::unique_lock<std::mutex> guard(approval->lock);
    auto until = GetTickCount64() + 120000;
    while (!state.cancelled && !approval->decision && GetTickCount64() < until)
        approval->cv.wait_for(guard, std::chrono::milliseconds(200));
    return !state.cancelled && approval->decision == 1;
}
}
void ToolApproval::respond(bool allow) {
    std::lock_guard<std::mutex> guard(lock);
    if (!decision) decision = allow ? 1 : -1;
    cv.notify_one();
}
void AppCore::toolRequest() {
    if (!reply) return;
    auto approval = std::atomic_load(&reply->approval);
    if (!approval) return;
    if (!visible || chat != activeChat || screen != Screen::Chat || action >= 0 || reply->cancelled ||
        !enabled(L"mcp", false)) {
        approval->respond(false);
        return;
    }
    if (chatGrants.count(activeChat + L":" + approval->server) ||
        enabled(L"trustedMCP:" + approval->server, false)) {
        approval->respond(true);
        return;
    }
    pendingTool = approval;
    confirm(L"Allow " + approval->name + L" once?   Ctrl+Shift+Enter allows this server for this chat.\n" +
                approval->args,
            [approval] { approval->respond(true); });
}
bool McpConnection::initialize(const std::atomic<bool>& stop) {
    if (stop) return false;
    if (!validEndpoint(destination)) {
        if (!child.start(destination, args)) return false;
    }
    auto response = call(
        L"initialize",
        LR"({"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"Tinycast Windows","version":"1.0.0"}})",
        stop);
    if (response.empty()) return false;
    auto init = JsonObject::Parse(response);
    if (init.GetNamedString(L"protocolVersion", L"") != version ||
        !init.GetNamedObject(L"capabilities").HasKey(L"tools"))
        return false;
    return !call(L"notifications/initialized", L"{}", stop).empty();
}
Str McpConnection::call(const Str& method, const Str& params, const std::atomic<bool>& stop) {
    if (stop) return {};
    bool notice = method == L"notifications/initialized";
    int seq = ++sequence;
    Str message = L"{\"jsonrpc\":\"2.0\",\"method\":\"" + method + L"\",\"params\":" + params +
                  (notice ? Str() : L",\"id\":" + to_wstring(seq)) + L"}";
    auto parse = [&](const Str& line) -> Str {
        auto doc = JsonObject::Parse(line);
        if (doc.GetNamedString(L"jsonrpc", L"") != L"2.0" || doc.GetNamedNumber(L"id", -1) != seq ||
            !doc.HasKey(L"result"))
            return {};
        return doc.GetNamedObject(L"result").Stringify().c_str();
    };
    if (child.process.h) {
        if (!child.send(message, false)) return {};
        if (notice) return L"{}";
        for (int i = 0; i < 16 && !stop; i++) {
            auto line = child.receive(false, stop);
            if (line.empty()) break;
            auto obj = JsonObject::Parse(line);
            if (obj.HasKey(L"id")) return parse(line);
        }
        return {};
    }
    Str headers = L"Content-Type: application/json\r\nAccept: application/json, text/event-stream\r\n";
    if (seq > 1) headers += Str(L"MCP-Protocol-Version: ") + version + L"\r\n";
    if (!session.empty()) headers += L"Mcp-Session-Id: " + session + L"\r\n";
    if (!token.empty()) headers += L"Authorization: Bearer " + token + L"\r\n";
    auto result = fetch(destination, message, headers);
    if (!result.session.empty()) session = result.session;
    if (notice && (result.status == 202 || result.status == 204 || result.status == 200)) return L"{}";
    if (result.status != 200) return {};
    auto data = trim(wide(result.body));
    if (data.empty()) return {};
    if (data.front() == L'{') return parse(data);
    for (auto& line : split(data, L'\n'))
        if (line.rfind(L"data:", 0) == 0) {
            auto obj = parse(trim(line.substr(5)));
            if (!obj.empty()) return obj;
        }
    return {};
}
Str toolChat(Reply& state, HWND w, const Str& initial, const std::function<Str(const Str&)>& complete) {
    auto payload = JsonObject::Parse(initial);
    auto messages = payload.GetNamedArray(L"messages");
    std::vector<std::unique_ptr<McpConnection>> active;
    std::map<Str, std::pair<McpConnection*, Str>> routes;
    JsonArray tools;
    for (auto& entry : state.servers) {
        if (state.cancelled) return {};
        auto server = std::make_unique<McpConnection>();
        server->id = entry[0];
        server->name = entry[1];
        server->destination = entry[2];
        server->args = entry[3];
        server->token = entry[4];
        try {
            if (!server->initialize(state.cancelled)) continue;
            auto listing = server->call(L"tools/list", L"{}", state.cancelled);
            auto list = JsonObject::Parse(listing).GetNamedArray(L"tools");
            auto target = server.get();
            active.push_back(std::move(server));
            for (auto tool : list) {
                if (routes.size() >= 64) break;
                auto obj = tool.GetObject();
                Str name = obj.GetNamedString(L"name").c_str();
                Str scoped = target->name + L"__" + name;
                if (name.empty() || scoped.size() > 64 ||
                    scoped.find_first_not_of(
                        L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != Str::npos ||
                    routes.count(scoped))
                    continue;
                JsonObject fn, descriptor;
                fn.Insert(L"name", JsonValue::CreateStringValue(scoped));
                fn.Insert(L"description",
                          JsonValue::CreateStringValue(obj.GetNamedString(L"description", L"")));
                fn.Insert(L"parameters", obj.GetNamedObject(L"inputSchema"));
                descriptor.Insert(L"type", JsonValue::CreateStringValue(L"function"));
                descriptor.Insert(L"function", fn);
                tools.Append(descriptor);
                routes[scoped] = {target, name};
            }
        } catch (winrt::hresult_error const&) {
        }
    }
    if (tools.Size()) payload.Insert(L"tools", tools);
    int calls = 0;
    for (int round = 0; round < state.toolRounds && !state.cancelled; ++round) {
        Str body = payload.Stringify().c_str();
        if (utf8(body).size() > 1048576) return L"Tool history reached the 1 MiB limit.";
        if (state.cancelled) return {};
        auto response = complete(body);
        if (response.empty()) return {};
        auto message =
            JsonObject::Parse(response).GetNamedArray(L"choices").GetObjectAt(0).GetNamedObject(L"message");
        if (!message.HasKey(L"tool_calls") || message.GetNamedArray(L"tool_calls").Size() == 0)
            return message.GetNamedString(L"content", L"").c_str();
        messages.Append(message);
        for (auto call : message.GetNamedArray(L"tool_calls")) {
            if (state.cancelled) return {};
            if (++calls > 100) return L"Tool call limit reached.";
            auto input = call.GetObject();
            auto fn = input.GetNamedObject(L"function");
            Str name = fn.GetNamedString(L"name").c_str();
            JsonObject params;
            bool parsed = JsonObject::TryParse(fn.GetNamedString(L"arguments", L""), params);
            Str text = L"Call declined or unavailable.";
            auto route = routes.find(name);
            if (parsed && route != routes.end() &&
                approved(state, w, route->second.first->id, name, params.Stringify().c_str())) {
                JsonObject args;
                args.Insert(L"name", JsonValue::CreateStringValue(route->second.second));
                args.Insert(L"arguments", params);
                Str returned;
                try {
                    returned =
                        route->second.first->call(L"tools/call", args.Stringify().c_str(), state.cancelled);
                } catch (winrt::hresult_error const&) {
                }
                text = returned.empty() ? L"Tool failed." : returned.substr(0, 32768);
            }
            JsonObject result;
            result.Insert(L"role", JsonValue::CreateStringValue(L"tool"));
            result.Insert(L"tool_call_id", JsonValue::CreateStringValue(input.GetNamedString(L"id")));
            result.Insert(L"content", JsonValue::CreateStringValue(text));
            messages.Append(result);
        }
    }
    return state.cancelled ? Str{} : L"Tool round limit reached. Change it in MCP settings.";
}
void AppCore::serverSettings() {
    source.emplace_back(Kind::Option, L"http", L"Add HTTP Server", L"", L"HTTPS", L"", 0xe710, Theme::blue);
    source.emplace_back(Kind::Option, L"stdio", L"Add Local Server", L"", L"Standard input and output", L"",
                        0xe710, Theme::purple);
    for (auto& item : source) {
        item.terms += item.name;
        item.title = tr(item.title);
        item.name = lower(item.title);
    }
    for (auto& entry : db.query("SELECT id,name,enabled FROM servers ORDER BY name"))
        source.emplace_back(Kind::Option, entry[0], entry[1], L"",
                            entry[2] == L"1"
                                ? (enabled(L"trustedMCP:" + entry[0], false) ? L"Always allow" : L"Ask")
                                : L"Paused",
                            L"", 0xe945, Theme::green);
}
void AppCore::addServer(bool local) {
    dialog(L"Server name. Use letters, numbers and underscores.", {}, [this, local](Str name) {
        if (name.empty() || name.size() > 24 ||
            name.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") !=
                Str::npos) {
            report(L"Invalid server name");
            return;
        }
        dialog(
            local ? L"Full path to a trusted local MCP .exe" : L"HTTPS MCP endpoint or HTTP localhost", {},
            [this, local, name](Str dest) {
                auto path = fs::path(dest);
                std::error_code ec;
                if (local ? (!path.is_absolute() || lower(path.extension().wstring()) != L".exe" ||
                             !fs::is_regular_file(path, ec))
                          : !validEndpoint(dest)) {
                    report(L"Invalid server address");
                    return;
                }
                auto save = [this, name, dest, local](Str args) {
                    confirm(
                        (local ? L"Allow this program to run as your Windows user during chat?\n"
                               : L"Connect and share tool requests with this server?\n") +
                            dest + L" " + args,
                        [this, name, dest, args] {
                            if (!db.exec("INSERT INTO servers VALUES(?,?,?,?,1)", {guid(), name, dest, args}))
                                report(L"Server name already used");
                            else
                                refresh();
                        });
                };
                if (local)
                    dialog(L"Command-line arguments. Do not put secrets here.", {}, save);
                else
                    save({});
            });
    });
}
void AppCore::serverAction(const Str& id) {
    if (id == L"http" || id == L"stdio") {
        addServer(id == L"stdio");
        return;
    }
    auto records = db.query("SELECT name,destination,args,enabled FROM servers WHERE id=?", {id});
    if (records.empty()) return;
    auto record = records.front();
    dialog(record[0] + L" • " + record[1], {}, [this, id, record](Str choice) {
        if (choice == L"Always allow") {
            confirm(L"Let " + record[0] +
                        L" run any tool without asking during chats on this PC? This includes future tools.",
                    [this, id] {
                        db.set(L"trustedMCP:" + id, L"1");
                        refresh();
                    });
        } else if (choice == L"Ask before calls") {
            chatGrants.clear();
            db.set(L"trustedMCP:" + id, L"0");
            refresh();
        } else if (choice == L"Remove") {
            confirm(L"Remove this server and its saved token?", [this, id] {
                cancelReply();
                stopProbe = true;
                chatGrants.clear();
                db.exec("DELETE FROM settings WHERE key=?", {L"trustedMCP:" + id});
                db.exec("DELETE FROM servers WHERE id=?", {id});
                if (!desktopTest) saveBearer(id, {});
                refresh();
            });
        } else if (choice == L"Bearer token")
            dialog(
                L"Token in Windows Credential Manager. Leave blank to remove.", {},
                [this, id](Str key) {
                    if (!desktopTest && !saveBearer(id, key)) report(L"Could not update token");
                },
                false, true);
        else if (choice == L"Test connection") {
            if (!enabled(L"mcp", false) || !enabled(L"ai") || record[3] != L"1" || probe.valid()) {
                report(L"Enable MCP, Quick AI and this server first");
                return;
            }
            stopProbe = false;
            probe = std::async(std::launch::async, [this, record, id] {
                CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                Str result = L"Could not connect to server";
                try {
                    McpConnection connection;
                    connection.destination = record[1];
                    connection.args = record[2];
                    if (!desktopTest) connection.token = bearer(id);
                    if (connection.initialize(stopProbe)) {
                        auto replyText = connection.call(L"tools/list", L"{}", stopProbe);
                        auto count = JsonObject::Parse(replyText).GetNamedArray(L"tools").Size();
                        result = to_wstring(count) + L" tools available";
                    }
                } catch (...) {
                }
                CoUninitialize();
                PostMessageW(hwnd, probeEvent, 0, 0);
                return result;
            });
            report(L"Connecting…");
        } else if (choice == L"Pause" || choice == L"Enable") {
            if (record[3] == L"1") {
                cancelReply();
                stopProbe = true;
                chatGrants.clear();
            }
            db.exec("UPDATE servers SET enabled=1-enabled WHERE id=?", {id});
            refresh();
        }
    });
    options = {L"Test connection", record[3] == L"1" ? L"Pause" : L"Enable", L"Remove"};
    options.push_back(enabled(L"trustedMCP:" + id, false) ? L"Ask before calls" : L"Always allow");
    if (validEndpoint(record[1])) options.push_back(L"Bearer token");
    selectOption(1);
}
void AppCore::configureTools() {
    if (!enabled(L"mcp", false) || !enabled(L"ai")) return;
    reply->toolRounds = std::clamp(integer(db.get(L"toolRounds"), 25), 1, 100);
    reply->servers =
        db.query("SELECT id,name,destination,args FROM servers WHERE enabled=1 ORDER BY name LIMIT 8");
    for (auto& row : reply->servers) row.push_back(desktopTest || testing ? Str{} : bearer(row[0]));
}
}
