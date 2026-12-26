#include "core.h"
#include <shlwapi.h>

namespace tc {
namespace {
Str attribute(const Str& token, const Str& field) {
    auto start = token.find(L" " + field + L"=");
    if (start == Str::npos) return {};
    start += field.size() + 2;
    if (start >= token.size()) return {};
    wchar_t end = token[start] == L'“' ? L'”' : token[start] == L'"' ? L'"' : L' ';
    if (end != L' ') ++start;
    return token.substr(start, token.find(end, start) - start);
}
Str argumentName(const Str& key) {
    if (key != L"query" && key != L"argument" && key.rfind(L"argument ", 0) != 0) return {};
    Str name = attribute(key, L"name");
    if (name.empty()) return L"Argument";
    return name[0] < 32 ? Str{} : name;
}
std::optional<Str> dateValue(const Str& token, time_t now) {
    auto name = token.substr(0, token.find(L' '));
    if (name != L"date" && name != L"time" && name != L"datetime" && name != L"day") return {};
    tm local{};
    if (localtime_s(&local, &now)) return {};
    for (auto part : split(attribute(token, L"offset"), L' ')) {
        if (part.empty()) continue;
        auto unit = part.back();
        part.pop_back();
        auto n = integer(part, 1000001);
        if (n > 100000 || n < -100000) return {};
        switch (unit) {
        case 'm':
            local.tm_min += n;
            break;
        case 'h':
            local.tm_hour += n;
            break;
        case 'd':
            local.tm_mday += n;
            break;
        case 'M':
            local.tm_mon += n;
            break;
        case 'y':
            local.tm_year += n;
            break;
        default:
            return {};
        }
    }
    local.tm_isdst = -1;
    auto t = mktime(&local);
    if (t == -1) return {};
    auto format = attribute(token, L"format");
    auto locale = attribute(token, L"locale");
    if (!format.empty() || !locale.empty()) {
        SYSTEMTIME st{};
        st.wYear = WORD(local.tm_year + 1900);
        st.wMonth = WORD(local.tm_mon + 1);
        st.wDay = WORD(local.tm_mday);
        st.wHour = WORD(local.tm_hour);
        st.wMinute = WORD(local.tm_min);
        st.wSecond = WORD(local.tm_sec);
        wchar_t buf[512]{};
        auto language = locale.empty() ? LOCALE_NAME_USER_DEFAULT : locale.c_str();
        auto fmt = format.empty() ? nullptr : format.c_str();
        if (name == L"time" ? GetTimeFormatEx(language, 0, &st, fmt, buf, 512)
                            : GetDateFormatEx(language, 0, &st, fmt, buf, 512, nullptr))
            return Str(buf);
        return {};
    }
    return when(name == L"day"    ? L"%A"
                : name == L"time" ? L"%H:%M"
                : name == L"date" ? L"%Y-%m-%d"
                                  : L"%Y-%m-%d %H:%M",
                t);
}
bool references(Db& db, Str& text) {
    size_t pos = 0;
    int left = 64;
    while ((pos = text.find(L"{snippet", pos)) != Str::npos) {
        auto end = text.find(L'}', pos);
        if (end == Str::npos) break;
        Str key = text.substr(pos + 1, end - pos - 1);
        auto name = key.rfind(L"snippet:", 0) == 0 ? trim(key.substr(8)) : attribute(key, L"name");
        if (name.empty()) {
            pos = end + 1;
            continue;
        }
        if (--left < 0) return false;
        auto body = db.scalar("SELECT body FROM items WHERE kind=? AND title=? COLLATE NOCASE",
                              {to_wstring(int(Kind::Snippet)), name});
        if (body.empty() || body.size() + text.size() > 2097152) return false;
        text.replace(pos, end - pos + 1, body);
    }
    return true;
}
}
Str AppCore::firstArgument(View body) {
    size_t begin, end;
    while (nextToken(body, begin, end)) {
        auto token = body.substr(begin + 1, end - begin - 1);
        auto name = argumentName(trim(token.substr(0, token.find(L'|'))));
        if (!name.empty()) return name;
        body.remove_prefix(end + 1);
    }
    return {};
}
void AppCore::useTemplate(Item item, Values arguments, bool copy) {
    bool link = item.kind == Kind::Link;
    if (!link && !references(db, item.value)) {
        report(L"Missing or recursive snippet reference");
        return;
    }
    const Str stamp = L"\x1fnow",
              clip = L"\x1f"
                     L"clip",
              selectedKey = L"\x1fselected";
    if (!arguments.count(stamp)) arguments[stamp] = to_wstring(time(nullptr));
    auto now = _wtoi64(arguments[stamp].c_str());
    Str needed;
    Strings choices;
    auto marker = L"\x1e" + guid() + L"\x1e";
    auto result = expand(
        item.value,
        [&](const Str& key) -> std::optional<Str> {
            if (key == L"clipboard") {
                if (!arguments.count(clip)) arguments[clip] = readClipboard();
                return arguments[clip];
            }
            if (key.rfind(L"clipboard offset=", 0) == 0) {
                auto offset = integer(attribute(key, L"offset"), -1);
                if (offset < 0 || offset > 500 || !capture) return Str();
                Str k = clip + key;
                if (!arguments.count(k))
                    arguments[k] = history.db.scalar(
                        "SELECT body FROM clips WHERE kind=0 ORDER BY rowid DESC LIMIT 1 OFFSET ?",
                        {to_wstring(offset)});
                return arguments[k];
            }
            if (key == L"selection" || key == L"selectedText") {
                if (!arguments.count(selectedKey)) {
                    if (!desktopTest && !testing && target) {
                        modal = true;
                        bring(target);
                        arguments[selectedKey] = selectedText(target);
                        bring(hwnd);
                        modal = false;
                    } else
                        arguments[selectedKey] = selection;
                }
                return arguments[selectedKey];
            }
            if (key == L"uuid") return guid();
            if (!link && key == L"cursor") return marker;
            if (auto date = dateValue(key, now)) return date;
            if (auto name = argumentName(key); !name.empty()) {
                auto opts = attribute(key, L"options");
                Strings allowed;
                for (auto& option : split(opts, L','))
                    if (!trim(option).empty()) allowed.push_back(trim(option));
                if (arguments.count(name) && !trim(arguments[name]).empty() &&
                    (allowed.empty() ||
                     std::find(allowed.begin(), allowed.end(), arguments[name]) != allowed.end()))
                    return arguments[name];
                if (auto value = attribute(key, L"default"); !value.empty()) return value;
                if (needed.empty()) {
                    needed = name;
                    choices = std::move(allowed);
                }
                return Str();
            }
            return {};
        },
        encode, link&& item.value.find(L":\\") == Str::npos && item.value.rfind(L"\\\\", 0) != 0);
    if (!needed.empty()) {
        auto title = needed + L" for " + item.title;
        dialog(title, {},
               [this, item = std::move(item), arguments = std::move(arguments), needed, copy](Str v) mutable {
                   arguments[needed] = v;
                   useTemplate(std::move(item), std::move(arguments), copy);
               });
        if (!choices.empty()) {
            options = std::move(choices);
            selectOption(1);
        }
        return;
    }
    if (result.empty()) {
        report(L"Expansion is empty or too large");
        return;
    }
    if (link) {
        result = trim(result);
        if (result.empty() || lower(result).rfind(L"tinycast:", 0) == 0 ||
            result.find_first_of(L"\r\n") != Str::npos) {
            report(L"Invalid quicklink destination");
            return;
        }
        if (result.find(L':') == Str::npos && PathIsRelativeW(result.c_str())) result = L"https://" + result;
        if (copy) {
            if (writeClipboard(result)) hide();
            return;
        }
        hide();
        if (desktopTest) {
            pendingQuery = result;
            return;
        }
        if (!launch(result)) report(L"Could not open quicklink");
    } else {
        auto cursor = result.find(marker);
        result = replace(result, marker, L"");
        if (cursor != Str::npos) {
            auto tail = result.substr(cursor);
            auto distance = std::count_if(tail.begin(), tail.end(),
                                          [](wchar_t c) { return c != L'\r' && (c < 0xdc00 || c > 0xdfff); });
            if (distance > 2048) {
                report(L"Cursor is too far from the end of the snippet");
                return;
            }
            pasteLeft = int(distance);
        }
        if (writeClipboard(result))
            paste();
        else
            report(L"Clipboard is busy");
    }
}

void AppCore::useCommand(Item item, Strings params) {
    if (!enabled(L"scripts", false)) return;
    int count = 0;
    for (int n = 1; n <= 9; n++)
        if (item.value.find(L"!TC_ARG" + to_wstring(n) + L"!") != Str::npos) count = n;
    if (int(params.size()) < count) {
        auto title = L"Argument " + to_wstring(params.size() + 1) + L" of " + to_wstring(count) + L" for " +
                     item.title;
        dialog(title, {}, [this, item, params](Str v) mutable {
            params.push_back(v);
            useCommand(item, std::move(params));
        });
        return;
    }
    confirm(L"Run “" + item.title + L"” in Command Prompt?\n" + item.value, [this, item, params] {
        if (!enabled(L"scripts", false) || desktopTest || testing) return;
        wchar_t dir[MAX_PATH]{};
        GetSystemDirectoryW(dir, MAX_PATH);
        Str exe = (fs::path(dir) / L"cmd.exe").wstring();
        Str line = L"\"" + exe + L"\" /d " + (params.empty() ? L"" : L"/v:on ") + L"/k " + item.value;
        // Delayed expansion reads arguments as data after cmd has parsed metacharacters.
        // Only the child receives the extra environment variables.
        auto environment = GetEnvironmentStringsW();
        if (!environment) {
            report(L"Could not read environment");
            return;
        }
        Strings vars;
        for (auto p = environment; *p; p += wcslen(p) + 1)
            if (_wcsnicmp(p, L"TC_ARG", 6)) vars.emplace_back(p);
        FreeEnvironmentStringsW(environment);
        for (size_t i = 0; i < params.size(); ++i)
            vars.push_back(L"TC_ARG" + to_wstring(i + 1) + L"=" + params[i]);
        std::sort(vars.begin(), vars.end(),
                  [](auto& a, auto& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
        Str block;
        for (auto& v : vars) {
            block += v;
            block.push_back(0);
        }
        block.push_back(0);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE,
                            CREATE_UNICODE_ENVIRONMENT | CREATE_NEW_CONSOLE, block.data(), nullptr, &si,
                            &pi)) {
            report(L"Could not start command");
            return;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        hide(false);
    });
}
}
