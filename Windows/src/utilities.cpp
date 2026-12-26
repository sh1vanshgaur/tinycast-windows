#include "core.h"

namespace tc {
namespace {
struct Pack {
    const wchar_t* key;
    const wchar_t* label;
    int icon;
    unsigned tint;
};
constexpr Pack textTools{L"pack:text", L"Text Tools · Case, word count, slugs and clean links", 0xe8d2, Theme::teal};
constexpr Pack developer{L"pack:developer", L"Developer Tools · UUID, Unix time and URL encoding", 0xe756, Theme::purple};
constexpr Pack web{L"pack:web", L"Web Searches · Maps, Wikipedia, Reddit and Stack Overflow", 0xe774, Theme::blue};
constexpr Pack colors{L"pack:colors", L"Palette Colors · Browse and copy hex colors", 0xe790, Theme::orange};
constexpr Pack quitApps{L"pack:force-quit", L"Force Quit Applications", 0xe8bb, Theme::red};
struct Utility {
    const Pack* pack;
    const wchar_t* prefix;
    const wchar_t* title;
    const wchar_t* url = nullptr;
};
constexpr Utility commands[]{
    {&textTools, L"words", L"Count Words and Characters"},
    {&textTools, L"upper", L"Uppercase Text"},
    {&textTools, L"lower", L"Lowercase Text"},
    {&textTools, L"title", L"Title Case"},
    {&textTools, L"slug", L"Make URL Slug"},
    {&textTools, L"cleanurl", L"Remove URL Tracking Parameters"},
    {&developer, L"uuid", L"Generate UUID"},
    {&developer, L"epoch", L"Unix Timestamp"},
    {&developer, L"urlencode", L"URL Encode"},
    {&developer, L"urldecode", L"URL Decode"},
    {&web, L"maps", L"Search Google Maps", L"https://www.google.com/maps/search/?api=1&query="},
    {&web, L"wiki", L"Search Wikipedia", L"https://en.wikipedia.org/wiki/Special:Search?search="},
    {&web, L"reddit", L"Search Reddit", L"https://www.reddit.com/search/?q="},
    {&web, L"so", L"Search Stack Overflow", L"https://stackoverflow.com/search?q="}
};
Str cleanUrl(const Str& input) {
    auto scheme = lower(input.substr(0, 8));
    if ((scheme.rfind(L"https://", 0) && scheme.rfind(L"http://", 0)) ||
        input.find_first_of(L" \t\r\n") != Str::npos) return {};
    auto hash = input.find(L'#'), query = input.find(L'?');
    if (query == Str::npos || query > hash) return input;
    auto result = input.substr(0, query);
    bool first = true;
    for (auto& field : split(input.substr(query + 1, hash - query - 1), L'&')) {
        auto key = lower(field.substr(0, field.find(L'=')));
        if (key.rfind(L"utm_", 0) == 0 || key == L"gclid" || key == L"fbclid" || key == L"msclkid" ||
            key == L"mc_cid" || key == L"mc_eid" || field.empty()) continue;
        result += (first ? L"?" : L"&") + field;
        first = false;
    }
    if (hash != Str::npos) result += input.substr(hash);
    return result;
}
Str counts(const Str& input) {
    size_t words = 0, chars = 0;
    bool space = true;
    for (auto c : input) {
        bool gap = iswspace(c) || c == 0xa0;
        if (space && !gap) ++words;
        space = gap;
        if (!IS_LOW_SURROGATE(c)) ++chars;
    }
    return to_wstring(words) + (words == 1 ? L" word · " : L" words · ") +
           to_wstring(chars) + (chars == 1 ? L" character" : L" characters");
}
Str transform(const Str& id, const Str& input) {
    if (id == L"words") return counts(input);
    if (id == L"upper") return convertClip(input, Conversion::Upper);
    if (id == L"lower") return convertClip(input, Conversion::Lower);
    if (id == L"title") return convertClip(input, Conversion::Title);
    if (id == L"slug") return slug(input);
    if (id == L"cleanurl") return cleanUrl(input);
    if (id == L"urlencode") return encode(input);
    if (id == L"urldecode") return decodeUrl(input).value_or(L"");
    if (id == L"epoch" && (input.size() <= 10 || input.size() == 13) &&
        input.find_first_not_of(L"0123456789") == Str::npos) {
        auto seconds = _wtoi64(input.c_str()) / (input.size() == 13 ? 1000 : 1);
        return when(L"%Y-%m-%d %H:%M:%S", seconds);
    }
    return {};
}
}
void AppCore::extensionManager() {
    auto toggle = [&](Str id, Str label, Str section, int icon, unsigned tint, bool initial) {
        source.emplace_back(Kind::Option, id, label, section, enabled(id, initial) ? L"On" : L"Off",
                            section, icon, tint);
    };
    for (auto pack : {&textTools, &developer, &web, &quitApps, &colors})
        toggle(pack->key, pack->label, L"Included extensions", pack->icon, pack->tint, pack != &colors);
    toggle(L"extensions", L"Enable external extensions", L"Local extensions", 0xe74c, Theme::purple, false);
    source.emplace_back(Kind::Option, L"extensionsDir", L"Open Extensions Folder", L"Local extensions",
                        L"Open", L"install", 0xe8b7, Theme::gold);
    if (enabled(L"extensions", false)) {
        source.emplace_back(Kind::Option, L"rescan", L"Reload Extensions", L"Local extensions",
                            to_wstring(extensions.commands.size()) + L" commands", L"", 0xe72c, Theme::purple);
        std::set<Str> seen;
        for (auto& [id, entry] : extensions.commands)
            if (seen.insert(entry.setting()).second)
                toggle(entry.setting(), entry.bundle + L" · " + entry.setting().substr(7), L"Installed",
                       0xe74c, Theme::purple, true);
    }
    translate(source);
}
void AppCore::addUtilities() {
    for (auto pack : {&textTools, &developer, &web}) {
        if (!enabled(pack->key) || (pack == &web && !enabled(L"quicklinks"))) continue;
        for (auto& cmd : commands) {
            if (cmd.pack != pack) continue;
            catalog.emplace_back(cmd.url ? Kind::WebSearch : Kind::Utility, cmd.prefix, cmd.title, L"", cmd.prefix, cmd.prefix,
                                 pack->icon, pack->tint);
        }
    }
    if (enabled(quitApps.key))
        catalog.emplace_back(Kind::Command, L"force-quit", quitApps.label, L"", L"Extensions",
                             L"kill end task app killer terminate frozen not responding process",
                             quitApps.icon, quitApps.tint);
    if (enabled(colors.key, false))
        catalog.emplace_back(Kind::Extension, L"builtin:colors", L"Browse Palette Colors", L"",
                             L"Palette Colors", L"hex", colors.icon, colors.tint);
    if (!enabled(L"extensions", false)) return;
    for (auto& [id, entry] : extensions.commands)
        if (enabled(entry.setting()) && (entry.searchUrl.empty() || enabled(L"quicklinks")))
            catalog.emplace_back(Kind::Extension, id, entry.title, L"", entry.bundle, entry.command,
                                 0xe74c, Theme::purple);
}
void AppCore::fillUtility(Item& item, const Str& argument) const {
    if (argument.empty()) return;
    if (argument.size() <= 2048) {
        for (auto& cmd : commands)
            if (cmd.url && item.id == cmd.prefix) {
                item.value = cmd.url + encode(argument);
                item.detail = argument;
                return;
            }
        item.value = transform(item.id, argument);
    }
    item.detail = item.id == L"epoch" ? L"Local time" : item.title;
    item.title = item.value.empty() ? L"Invalid input" : item.value;
}
void AppCore::runUtility(const Item& item, bool copy) {
    if (!available(item.id)) return;
    if (item.value.empty() && item.detail != item.id) {
        report(L"Check the input and try again");
        return;
    }
    if (item.kind == Kind::WebSearch && !item.value.empty() && !copy) {
        hide();
        if (desktopTest) pendingQuery = item.value;
        else if (!launch(item.value)) report(L"Could not open the search");
        return;
    }
    Str result = item.value;
    if (item.id == L"uuid") result = lower(guid());
    if (item.id == L"epoch" && result.empty()) result = to_wstring(time(nullptr));
    if (result.empty()) {
        setQuery(item.id + L" ");
        changed();
        return;
    }
    if (writeClipboard(result)) hide();
    else report(L"Clipboard is busy");
}
}
