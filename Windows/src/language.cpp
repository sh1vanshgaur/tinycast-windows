#include "core.h"
#define UCHAR_TYPE wchar_t
#include <icu.h>

namespace tc {
namespace {
Str rateAge(const Language& language, time_t updated, time_t now) {
    if (updated <= 0 || updated > now) return {};
    auto elapsed = now - updated;
    if (elapsed < 60) return language.text(L"less than a minute ago");
    auto unit = elapsed < 3600    ? UDAT_REL_UNIT_MINUTE
                : elapsed < 86400 ? UDAT_REL_UNIT_HOUR
                                  : UDAT_REL_UNIT_DAY;
    auto count = elapsed / (elapsed < 3600 ? 60 : elapsed < 86400 ? 3600 : 86400);
    UErrorCode status = U_ZERO_ERROR;
    auto formatter = ureldatefmt_open(utf8(language.code).c_str(), nullptr, UDAT_STYLE_LONG,
                                      UDISPCTX_CAPITALIZATION_NONE, &status);
    if (!formatter) return {};
    wchar_t text[96]{};
    auto length = ureldatefmt_formatNumeric(formatter, -double(count), unit, text, 96, &status);
    ureldatefmt_close(formatter);
    return U_SUCCESS(status) && length > 0 ? Str(text, length) : Str{};
}
}
bool CurrencyCard::updateCaption(const Language& language, time_t now) {
    auto age = rateAge(language, updated, now);
    auto next = age.empty() ? language.text(L"Cached")
                : cached    ? language.text(L"Cached") + L" · " + age
                            : replace(language.text(L"Updated {age}"), L"{age}", age);
    if (next == caption) return false;
    caption = std::move(next);
    return true;
}

const Values& languages() {
    static const Values choices{{L"system", L"System default"},
                                {L"en", L"English"},
                                {L"de", L"Deutsch"},
                                {L"es", L"Español"},
                                {L"fr", L"Français"},
                                {L"ja", L"日本語"},
                                {L"ko", L"한국어"},
                                {L"pt", L"Português"},
                                {L"ru", L"Русский"},
                                {L"zh-Hans", L"简体中文"}};
    return choices;
}
void Language::load(Str lang) {
    if (lang == L"system") {
        wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
        GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
        lang = Str(name).substr(0, 2);
        if (lang == L"zh") lang = L"zh-Hans";
    }
    if (!languages().count(lang)) lang = L"en";
    if (code == lang) return;
    code = lang;
    labels.clear();
    if (lang == L"en") return;
    static const Strings packs{L"de", L"es", L"fr", L"ja", L"ko", L"pt", L"ru", L"zh-Hans"};
    auto pos = std::find(packs.begin(), packs.end(), lang);
    if (pos == packs.end()) return;
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(100 + int(pos - packs.begin())), RT_RCDATA);
    auto data = resource ? LoadResource(nullptr, resource) : nullptr;
    auto bytes = data ? static_cast<const char*>(LockResource(data)) : nullptr;
    if (!bytes) return;
    auto input = wide(std::string_view(bytes, SizeofResource(nullptr, resource)));
    for (auto& line : split(input, L'\n')) {
        auto tab = line.find(L'\t');
        if (tab != Str::npos) labels.emplace(line.substr(0, tab), line.substr(tab + 1));
    }
}
Str Language::text(const Str& label) const {
    auto foundLabel = labels.find(label);
    return foundLabel != labels.end() ? foundLabel->second : label;
}
void AppCore::translate(Items& items) {
    if (language.labels.empty()) return;
    for (auto& item : items) {
        if (item.kind != Kind::Command && item.kind != Kind::Option && item.kind != Kind::System &&
            item.kind != Kind::Setting && item.kind != Kind::Window)
            continue;
        auto label = tr(item.title);
        if (label != item.title) {
            item.terms += L" " + item.name;
            item.title = label;
            item.name = lower(label);
        }
        if (item.kind == Kind::Option) item.terms += L" " + lower(tr(item.value));
    }
}
void AppCore::localizeSettings() {
    auto key = db.get(L"language", desktopTest || testing ? L"en" : L"system");
    for (auto& [id, label] : languages())
        source.emplace_back(Kind::Option, id, tr(label), L"", key == id ? L"✓" : L"", id, 0xe775,
                            Theme::blue);
}
}
