#include "core.h"
#include <winhttp.h>
#include <wincred.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
constexpr auto targetName = L"Tinycast.Windows/QuickAI";
struct Internet {
    HINTERNET h;
    ~Internet() {
        if (h) WinHttpCloseHandle(h);
    }
};
Str request(const Str& url, const std::string& body, const Str& token, Reply* state = nullptr,
            HWND window = nullptr) {
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
        DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return {};
    Str host(parts.lpszHostName, parts.dwHostNameLength);
    bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && (parts.nScheme != INTERNET_SCHEME_HTTP ||
                    (host != L"localhost" && host != L"127.0.0.1" && host != L"::1")))
        return {};
    if (!validEndpoint(url)) return {};
    Str path = parts.dwUrlPathLength ? Str(parts.lpszUrlPath, parts.dwUrlPathLength) : L"/";
    if (parts.dwExtraInfoLength) path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    Internet session{WinHttpOpen(L"Tinycast Windows",
                                 secure ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h) return {};
    WinHttpSetTimeouts(session.h, 6000, 6000, 10000, 45000);
    Internet conn{WinHttpConnect(session.h, host.c_str(), parts.nPort, 0)};
    if (!conn.h) return {};
    Internet req{WinHttpOpenRequest(conn.h, body.empty() ? L"GET" : L"POST", path.c_str(), nullptr,
                                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    secure ? WINHTTP_FLAG_SECURE : 0)};
    if (!req.h) return {};
    DWORD disable = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS;
    if (!WinHttpSetOption(req.h, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof disable)) return {};
    Str headers = L"Accept: application/json, text/event-stream\r\nContent-Type: application/json\r\n";
    if (!token.empty()) headers += L"Authorization: Bearer " + token + L"\r\n";
    if (!WinHttpSendRequest(req.h, headers.c_str(), DWORD(-1),
                            body.empty() ? nullptr : const_cast<char*>(body.data()), DWORD(body.size()),
                            DWORD(body.size()), 0) ||
        !WinHttpReceiveResponse(req.h, nullptr))
        return {};
    DWORD status = 0, n = sizeof status;
    if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status,
                             &n, nullptr) ||
        status != 200)
        return {};
    std::string result;
    size_t parsed = 0;
    bool events = false;
    char buf[8192];
    for (;;) {
        if (state && state->cancelled) return {};
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(req.h, &available)) return {};
        if (!available) break;
        if (!WinHttpReadData(req.h, buf, std::min<DWORD>(available, sizeof buf), &n)) return {};
        if (!n) break;
        if (result.size() + n > 2 * 1024 * 1024) return {};
        result.append(buf, n);
        if (!state) continue;
        // Keep incomplete UTF-8 and JSON until a complete event line arrives.
        for (;;) {
            auto end = result.find('\n', parsed);
            if (end == std::string::npos) break;
            auto line = std::string_view(result).substr(parsed, end - parsed);
            parsed = end + 1;
            if (line.substr(0, 5) != "data:") continue;
            events = true;
            auto data = trim(wide(line.substr(5)));
            if (data == L"[DONE]") return state->partial;
            auto choices = JsonObject::Parse(data).GetNamedArray(L"choices");
            if (!choices.Size()) continue;
            auto delta = choices.GetObjectAt(0).GetNamedObject(L"delta").GetNamedString(L"content", L"");
            if (delta.empty()) continue;
            std::lock_guard<std::mutex> guard(state->lock);
            if (state->partial.size() + delta.size() > 262144) return {};
            state->partial += delta.c_str();
            if (!state->notified) state->notified = PostMessageW(window, deltaEvent, 0, 0) != FALSE;
        }
    }
    return events ? state->partial : wide(result);
}
}
bool credential(const Str& key) {
    if (key.empty())
        return CredDeleteW(targetName, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    if (key.size() * 2 > CRED_MAX_CREDENTIAL_BLOB_SIZE || key.find_first_of(L"\r\n") != Str::npos)
        return false;
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = const_cast<LPWSTR>(targetName);
    c.CredentialBlobSize = DWORD(key.size() * 2);
    c.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<wchar_t*>(key.data()));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&c, 0) != FALSE;
}
Str askAI(Str endpoint, Str model, const Table& messages, Reply& state, HWND window, bool stream,
          bool isolated) {
    try {
        JsonObject payload;
        payload.Insert(L"model", JsonValue::CreateStringValue(model));
        JsonArray array;
        for (auto& r : messages) {
            JsonObject entry;
            entry.Insert(L"role", JsonValue::CreateStringValue(r[0]));
            entry.Insert(L"content", JsonValue::CreateStringValue(r[1]));
            array.Append(entry);
        }
        payload.Insert(L"messages", array);
        if (stream && state.servers.empty()) payload.Insert(L"stream", JsonValue::CreateBooleanValue(true));
        Str token;
        PCREDENTIALW c = nullptr;
        if (!isolated && CredReadW(targetName, CRED_TYPE_GENERIC, 0, &c)) {
            token.assign(reinterpret_cast<wchar_t*>(c->CredentialBlob), c->CredentialBlobSize / 2);
            CredFree(c);
        }
        if (!state.servers.empty())
            return toolChat(state, window, payload.Stringify().c_str(), [&](const Str& body) {
                return request(endpoint, utf8(body), token, &state, window);
            });
        auto result = request(endpoint, utf8(payload.Stringify().c_str()), token, &state, window);
        if (!state.partial.empty()) return result;
        if (result.empty()) return {};
        auto response = JsonObject::Parse(result);
        return response.GetNamedArray(L"choices")
            .GetObjectAt(0)
            .GetNamedObject(L"message")
            .GetNamedString(L"content")
            .c_str();
    } catch (winrt::hresult_error const&) {
        return {};
    }
}
RateSnapshot parseRates(const Str& response, time_t now) {
    RateSnapshot snapshot;
    try {
        auto json = JsonObject::Parse(response);
        if (!json.GetNamedBoolean(L"success")) return {};
        auto base = lower(json.GetNamedString(L"source").c_str());
        auto valid = [](const Str& s) {
            return s.size() == 3 && s.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz") == Str::npos;
        };
        if (!valid(base)) return {};
        double timestamp = json.GetNamedNumber(L"timestamp");
        if (!(timestamp > 0 && timestamp <= double(now) + 86400)) return {};
        time_t published = time_t(timestamp);
        std::tm utc{};
        wchar_t date[16]{};
        if (gmtime_s(&utc, &published) || !wcsftime(date, 16, L"%Y-%m-%d", &utc)) return {};
        snapshot.date = date;
        auto quotes = json.GetNamedObject(L"quotes");
        if (quotes.Size() > 512) return {};
        for (auto pair : quotes) {
            auto key = lower(pair.Key().c_str());
            if (key.size() != 6 || key.compare(0, 3, base) || !valid(key.substr(3))) continue;
            double value = pair.Value().GetNumber();
            if (value > 0 && std::isfinite(value)) snapshot.quotes[key.substr(3)] = value;
        }
        snapshot.quotes[base] = 1;
        if (!snapshot.quotes.count(L"usd") || !snapshot.quotes.count(L"eur") ||
            !snapshot.quotes.count(L"inr")) return {};
    } catch (winrt::hresult_error const&) {
        return {};
    }
    return snapshot;
}
void AppCore::requestRates() {
    if (ratesEnabled) {
        if (!rateJob.valid()) scheduleRates(true);
        report(L"Refreshing exchange rates…");
        return;
    }
    confirm(L"Download exchange rates from tinycast.dev? Tinycast caches the table locally and refreshes "
            L"it on demand. Your amounts and searches stay on this PC.", [this] {
        if (!db.set(L"rates", L"1")) {
            report(L"Could not save this setting");
            return;
        }
        ratesEnabled = true;
        scheduleRates(true);
        refresh();
    });
}
void AppCore::scheduleRates(bool force) {
    if (testing || (desktopTest && testRateUrl.empty()) || rateJob.valid() || !ratesEnabled) return;
    auto now = time(nullptr);
    if (!force && ((now >= rateTime && now - rateTime < 86400 && !rates.empty()) ||
                   (now >= rateAttempt && now - rateAttempt < 300))) return;
    rateAttempt = now;
    rateFailed = false;
    Str url = desktopTest ? testRateUrl : L"https://tinycast.dev/api/v1/currencies";
    rateJob = std::async(std::launch::async, [w = hwnd, url] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        auto response = fetch(url, {}, {}, 65536);
        RateSnapshot result;
        if (response.status == 200) result = parseRates(wide(response.body), time(nullptr));
        CoUninitialize();
        PostMessageW(w, ratesEvent, 0, 0);
        return result;
    });
}
void AppCore::finishRates() {
    if (!rateJob.valid()) return;
    auto snapshot = rateJob.get();
    if (rateDiscard || !ratesEnabled) {
        rateDiscard = false;
        if (ratesEnabled) scheduleRates(true);
        return;
    }
    rateFailed = true;
    if (!snapshot.quotes.empty() && snapshot.date >= rateDate && db.exec("BEGIN IMMEDIATE")) {
        bool stored = db.exec("DELETE FROM rates");
        for (auto& [key, quote] : snapshot.quotes) {
            wchar_t text[48]{};
            swprintf_s(text, L"%.17g", quote);
            if (!stored || !db.exec("INSERT INTO rates VALUES(?,?)", {key, text})) {
                stored = false;
                break;
            }
        }
        auto now = time(nullptr);
        if (stored && db.set(L"rateTime", to_wstring(now)) && db.set(L"rateDate", snapshot.date) &&
            db.exec("COMMIT")) {
            rates = std::move(snapshot.quotes);
            rateDate = std::move(snapshot.date);
            rateTime = now;
            rateFailed = false;
        } else
            db.exec("ROLLBACK");
    }
    if (!visible || action >= 0 || screen != Screen::Home) return;
    if (current() && (current()->id == L"rates" || current()->id == L"currency")) {
        filter();
        draw();
    } else if (current() && current()->id == L"refresh-rates")
        report(rateFailed ? L"Could not refresh exchange rates" : L"Exchange rates updated");
}
void AppCore::setAnswer(Str text) {
    lastAnswer = {};
    aiResponse = std::move(text);
}
void AppCore::loadTranscript() {
    transcript.clear();
    setAnswer({});
    auto entries = db.query(
        "SELECT role,substr(body,1,8192) FROM messages WHERE chat=? ORDER BY rowid DESC LIMIT 12", {chat});
    // Keep role boundaries from SQLite, even when the user quotes speaker names.
    if (!entries.empty() && entries.front()[0] == L"assistant") {
        setAnswer(db.scalar("SELECT body FROM messages WHERE chat=? ORDER BY rowid DESC LIMIT 1", {chat}));
        entries.erase(entries.begin());
    }
    for (auto i = entries.rbegin(); i != entries.rend(); ++i)
        transcript.push_back({(*i)[0] == L"user", std::move((*i)[1]), {}});
}
void AppCore::streamReply() {
    if (!reply) return;
    {
        std::lock_guard<std::mutex> guard(reply->lock);
        reply->notified = false;
        if (reply->cancelled || activeChat != chat || !visible || screen != Screen::Chat) return;
        setAnswer(reply->partial);
    }
    draw();
}
void AppCore::cancelReply() {
    if (!reply || reply->cancelled.exchange(true)) return;
    if (pendingTool) {
        pendingTool->respond(false);
        pendingTool.reset();
    }
    if (activeChat == chat) {
        setAnswer(tr(L"Stopped"));
        draw();
    }
}
void AppCore::ask(Str question) {
    if (aiJob.valid()) {
        report(L"Waiting for the current response");
        return;
    }
    Str url = db.get(L"endpoint"), model = db.get(L"model");
    if (url.empty() || model.empty()) {
        navigate(Screen::Settings, L"Quick AI");
        return;
    }
    activeChat = chat;
    db.exec("INSERT INTO messages VALUES(?,'user',?)", {chat, question});
    auto historyRows = db.query("SELECT role,substr(body,1,16384) FROM messages "
                                "WHERE chat=? ORDER BY rowid DESC LIMIT 16",
                                {chat});
    std::reverse(historyRows.begin(), historyRows.end());
    loadTranscript();
    setAnswer(tr(L"Thinking…"));
    reply = std::make_shared<Reply>();
    configureTools();
    offset = 1000000;
    setQuery(L"");
    draw();
    aiJob = std::async(std::launch::async,
                       [w = hwnd, url, model, messages = std::move(historyRows), state = reply,
                        stream = enabled(L"stream"), isolated = desktopTest || testing] {
                           CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                           auto answer = askAI(url, model, messages, *state, w, stream, isolated);
                           CoUninitialize();
                           PostMessageW(w, aiEvent, 0, 0);
                           return answer;
                       });
}
}
