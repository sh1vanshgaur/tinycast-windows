#include "core.h"
#include <shlwapi.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace tc {
std::optional<Str> decodeUrl(Str text) {
    if (text.empty()) return Str{};
    if (text.size() > 2048 || text.find(L'\0') != Str::npos) return {};
    for (size_t p = 0; (p = text.find(L'%', p)) != Str::npos; p += 3)
        if (p + 2 >= text.size() || !iswxdigit(text[p + 1]) || !iswxdigit(text[p + 2]) ||
            text.substr(p, 3) == L"%00")
            return {};
    wchar_t buf[2049]{};
    DWORD n = 2049;
    if (FAILED(UrlUnescapeW(text.data(), buf, &n, URL_UNESCAPE_AS_UTF8))) return {};
    return Str(buf);
}
Str slug(const Str& value) {
    Str out;
    for (wchar_t c : lower(value)) {
        if (iswalnum(c))
            out += c;
        else if (!out.empty() && out.back() != L'-')
            out += L'-';
    }
    if (!out.empty() && out.back() == L'-') out.pop_back();
    return out;
}
void AppCore::route(const Str& url) {
    if (url.size() > 2047 || url.rfind(L"tinycast://", 0) != 0 || modal || submit || action >= 0) return;
    auto path = url.substr(11);
    auto question = path.find(L'?');
    Values arguments;
    Str term;
    if (question != Str::npos) {
        auto fields = split(path.substr(question + 1), L'&');
        path.resize(question);
        for (auto& field : fields) {
            auto equal = field.find(L'=');
            if (equal == Str::npos) return;
            auto name = field.substr(0, equal);
            auto value = decodeUrl(field.substr(equal + 1));
            if (!value) return;
            if (name == L"fallbackText")
                term = *value;
            else if (name == L"arguments") {
                try {
                    auto obj = winrt::Windows::Data::Json::JsonObject::Parse(*value);
                    for (auto kv : obj) {
                        Str key = kv.Key().c_str();
                        if (key.empty() || key[0] < 32) return;
                        arguments[key] = kv.Value().GetString().c_str();
                    }
                } catch (winrt::hresult_error const&) {
                    return;
                }
            } else
                return;
        }
    }
    if (path.empty()) return;
    auto slash = path.find(L'/');
    Str area = path.substr(0, slash);
    auto decoded = decodeUrl(slash == Str::npos ? Str() : path.substr(slash + 1));
    if (!decoded) return;
    Str id = *decoded;
    Str title;
    std::function<void()> go;
    bool remember = false;
    if (area == L"search" || area == L"settings") {
        remember = true;
        title = area == L"search" ? L"Search Tinycast" : L"Settings";
        go = [this, area, id, term] {
            backStack.clear();
            navigate(area == L"settings" ? Screen::Settings : Screen::Home, term.empty() ? id : term, false);
        };
    } else if (area == L"note" && enabled(L"notes") && !id.empty() &&
               id.find_first_of(L"\\/:") == Str::npos) {
        if (fs::path(id).extension() != L".md") id += L".md";
        auto file = folder / L"Notes" / id;
        auto attrs = GetFileAttributesW(file.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES &&
            !(attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) {
            title = id;
            go = [this, file, id] { editor(Kind::Note, id, file.stem().wstring(), readFile(file)); };
        }
    } else {
        for (auto& item : catalog) {
            if (item.id == L"run-shell-command" || item.id == L"quit") continue;
            bool matches = area == L"command" && item.id == id;
            if (area == L"window-command") matches = item.kind == Kind::Window && slug(item.title) == id;
            if (area == L"system-action")
                matches = item.kind == Kind::System && (slug(item.title) == id || item.id == id);
            if (area == L"quick-action")
                matches = item.kind == Kind::QuickAction && lower(item.id) == lower(id);
            if (area == L"quicklink") matches = item.kind == Kind::Link && lower(item.id) == lower(id);
            if (area == L"snippet")
                matches = item.kind == Kind::Snippet && (lower(item.id) == lower(id) || item.title == id);
            if (area == L"custom-command") matches = item.kind == Kind::Script && lower(item.id) == lower(id);
            if (area == L"window-layout") matches = item.kind == Kind::Layout && lower(item.id) == lower(id);
            if (area == L"window-room") matches = item.kind == Kind::Room && lower(item.id) == lower(id);
            if (!matches) continue;
            title = item.title;
            remember = item.id == L"search-emoji" || item.id == L"search-notes" ||
                       item.id == L"calculator-history" || item.id == L"search-snippets" ||
                       item.id == L"clipboard-history" || item.id == L"search-quicklinks";
            go = [this, item, arguments, term]() mutable {
                if (!available(item.id)) return;
                if (item.kind == Kind::Link || item.kind == Kind::Snippet) {
                    item.value = db.scalar("SELECT body FROM items WHERE id=?", {item.id});
                    if (!term.empty()) arguments.emplace(L"Argument", term);
                    useTemplate(item, arguments);
                    return;
                }
                run(item.id);
                if (!term.empty() && visible && !submit && screen != Screen::Home && screen != Screen::Chat) {
                    setQuery(term);
                    changed();
                }
            };
            break;
        }
    }
    if (!go) {
        report(L"Unknown or unavailable link");
        return;
    }
    if (remember && db.scalar("SELECT url FROM consent WHERE url=?", {url}) == url) {
        go();
        return;
    }
    Str promptText = L"Allow “" + title + L"” from a link?";
    if (!term.empty()) promptText += L"\n" + term;
    if (!arguments.empty()) promptText += L"\n" + to_wstring(arguments.size()) + L" supplied arguments";
    if (remember) promptText += L"\nCtrl+Shift+Enter always allows this exact link.";
    confirm(promptText, [this, remember, url, go] {
        if (remember && GetKeyState(VK_SHIFT) < 0) db.exec("INSERT OR IGNORE INTO consent VALUES(?)", {url});
        go();
    });
}
}
