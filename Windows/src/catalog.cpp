#include "core.h"
#include <shlobj.h>

namespace tc {
using Theme::blue;
using Theme::gold;
using Theme::green;
using Theme::orange;
using Theme::purple;
using Theme::red;
using Theme::teal;
namespace {
Str group(Kind kind) {
    switch (kind) {
    case Kind::App:
        return L"Applications";
    case Kind::System:
        return L"System Actions";
    case Kind::Setting:
        return L"System Settings";
    case Kind::Window:
        return L"Window Management";
    case Kind::Link:
        return L"Quicklinks";
    case Kind::Utility:
    case Kind::WebSearch:
    case Kind::Extension:
        return L"Extensions";
    case Kind::Snippet:
        return L"Snippets";
    case Kind::Script:
        return L"Custom Commands";
    case Kind::QuickAction:
        return L"Quick Actions";
    case Kind::Room:
        return L"Rooms";
    case Kind::Layout:
        return L"Window Layouts";
    default:
        return L"Commands";
    }
}
bool belongs(Screen screen, Kind kind) {
    return (screen == Screen::Snippets && kind == Kind::Snippet) ||
           (screen == Screen::Links && kind == Kind::Link) ||
           (screen == Screen::Scripts && kind == Kind::Script) ||
           (screen == Screen::Layouts && (kind == Kind::Layout || kind == Kind::Room));
}
}

bool AppCore::enabled(const Str& key, bool fallback) { return db.get(key, fallback ? L"1" : L"0") == L"1"; }
const Rank& AppCore::rank(const Str& id) const {
    static const Rank empty;
    auto i = ranking.find(id);
    return i == ranking.end() ? empty : i->second;
}
void AppCore::readSettings() {
    language.load(db.get(L"language", (testing || desktopTest) ? L"en" : L"system"));
    rememberSearches = enabled(L"rememberSearches");
    if (!rememberSearches) recentSearches.clear();
    compact = enabled(L"compact", false);
    animations = enabled(L"animations", false);
    transparency = std::clamp(integer(db.get(L"transparency")), 0, 30);
    auto accentName = db.get(L"accent");
    highlight = accentName == L"Mint"     ? teal
                : accentName == L"Violet" ? purple
                : accentName == L"Amber"  ? gold
                : accentName == L"Rose"   ? red
                                          : blue;
    widgets = enabled(L"widgets", false);
    capture = !startWithoutClipboard && enabled(L"clipboard");
    columns = std::clamp(integer(db.get(L"columns"), 9), 6, 10);
    tone = std::clamp(integer(db.get(L"tone")), 0, 5);
    gap = std::clamp(integer(db.get(L"gap")), 0, 64);
    light = db.get(L"theme") == L"Light";
    if (db.get(L"theme") == L"System") {
        DWORD mode = 0, n = sizeof mode;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &mode, &n);
        light = mode != 0;
    }
    scope = db.get(L"scope");
    if (scope.empty()) {
        PWSTR path = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &path))) scope = path;
        CoTaskMemFree(path);
    }
    cards.clear();
    for (auto& id : split(db.get(L"cards", L"clock,battery,notes,clipboard"), L','))
        if (cards.size() < 4 &&
            std::any_of(gallery().begin(), gallery().end(), [&](auto& card) { return card.id == id; }))
            cards.push_back(id);
    updateCards();
    ranking.clear();
    for (auto& r : db.query("SELECT id,fav,uses,last,chord,hidden,alias FROM ranking"))
        ranking[r[0]] = {integer(r[1]), integer(r[2]), integer(r[4]),
                         r[5] == L"1",  lower(r[6]),   _wtoi64(r[3].c_str())};
    rates.clear();
    ratesEnabled = enabled(L"rates", false);
    rateTime = _wtoi64(db.get(L"rateTime").c_str());
    rateDate = db.get(L"rateDate");
    wchar_t local[8]{};
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SINTLSYMBOL, local, 8);
    homeCurrency = lower(local);
    if (ratesEnabled)
        for (auto& r : db.query("SELECT code,quote FROM rates")) rates[r[0]] = _wtof(r[1].c_str());
}
void AppCore::buildCatalog() {
    catalog.clear();
    auto cmd = [&](Str id, Str title, int icon, unsigned tint, Str words = {}) {
        catalog.emplace_back(Kind::Command, id, title, L"", L"Command", words, icon, tint);
    };
    if (capture) {
        cmd(L"clipboard-history", L"Clipboard History", 0xe77f, blue, L"copy paste clips");
        cmd(L"paste-sequentially", L"Paste Sequentially", 0xe8d4, blue);
    }
    cmd(L"search-emoji", L"Emoji & Symbols", 0xe76e, orange, L"search emoji picker smiley");
    cmd(L"timers", L"Timers", 0xe916, orange, L"countdown reminders alarms");
    cmd(L"search-files", L"Search Files", 0xe8b7, gold, L"folders documents explorer");
    cmd(L"calculator-history", L"Calculator History", 0xe8ef, green, L"math calculations");
    cmd(L"currency-converter", L"Currency Converter", 0xe8ef, green, L"exchange money forex usd inr");
    cmd(L"refresh-rates", L"Refresh Exchange Rates", 0xe72c, green, L"currency download forex");
    cmd(L"show-notes", L"Show Notes", 0xe70b, gold, L"floating note scratchpad");
    cmd(L"create-note", L"Create Note", 0xe70f, gold, L"new note markdown");
    cmd(L"search-notes", L"Search Notes", 0xe8a5, gold);
    cmd(L"setup", L"Welcome to Tinycast", 0xe946, blue, L"setup onboarding guide");
    cmd(L"settings", L"Tinycast Settings", 0xe713, 0xb4b4bc, L"preferences options");
    cmd(L"search-snippets", L"Search Snippets", 0xe943, gold, L"text templates");
    cmd(L"create-snippet", L"Create Snippet", 0xe943, gold);
    cmd(L"import-quicklinks", L"Import Quicklinks", 0xe8b5, blue);
    cmd(L"export-quicklinks", L"Export Quicklinks", 0xe898, blue);
    cmd(L"import-settings", L"Import Settings, Snippets & Quicklinks", 0xe8b5, blue, L"backup restore");
    cmd(L"export-settings", L"Export Settings, Snippets & Quicklinks", 0xe898, blue, L"backup");
    cmd(L"search-quicklinks", L"Search Quicklinks", 0xe71b, blue, L"links bookmarks");
    cmd(L"create-quicklink", L"Create Quicklink", 0xe71b, blue, L"links bookmarks");
    cmd(L"switch-windows", L"Switch Windows", 0xe8c4, teal, L"running applications");
    cmd(L"switch-windows-backwards", L"Switch Windows Backwards", 0xe8c4, teal);
    cmd(L"search-menu-items", L"Search Menu Bar Items", 0xe700, teal);
    cmd(L"custom-size", L"Custom Window Size", 0xe737, purple, L"resize dimensions");
    cmd(L"capture-window-layout", L"Capture Window Layout", 0xe737, purple);
    cmd(L"create-room", L"Create Room", 0xe8a9, purple);
    cmd(L"switch-room", L"Switch Room or Layout", 0xe8a9, purple);
    cmd(L"leave-room", L"Leave Room", 0xe72b, purple);
    cmd(L"open-camera", L"Open Camera", 0xe722, green);
    cmd(L"dictation", L"Start Dictation", 0xe720, red, L"voice typing speech");
    cmd(L"ai-chat", L"Quick AI", 0xe945, purple, L"ask chat");
    cmd(L"ai-chat-window", L"AI Chat History", 0xe8bd, purple, L"conversations");
    cmd(L"create-quick-action", L"Create Quick Action", 0xe945, purple, L"prompt selection AI");
    cmd(L"fix-grammar", L"Fix Grammar", 0xe8c8, purple);
    cmd(L"rewrite", L"Rewrite", 0xe70f, purple);
    cmd(L"summarize", L"Summarize", 0xe8fd, purple);
    cmd(L"translate", L"Translate", 0xe775, purple);
    cmd(L"define", L"Define Word", 0xe82d, gold, L"dictionary");
    cmd(L"my-schedule", L"My Schedule", 0xe787, red, L"calendar events");
    cmd(L"create-event", L"Create Event", 0xe787, red, L"calendar meeting");
    cmd(L"join-next-meeting", L"Join Next Meeting", 0xe714, blue);
    cmd(L"manage-widgets", L"Manage Widgets", 0xe80a, teal);
    cmd(L"create-custom-command", L"Create Custom Command", 0xe756, green, L"shell script");
    cmd(L"search-custom-commands", L"Search Custom Commands", 0xe756, green, L"shell scripts");
    cmd(L"run-shell-command", L"Run Shell Command", 0xe756, green, L"cmd terminal");
    cmd(L"refresh", L"Refresh Applications", 0xe72c, blue, L"rescan");
    cmd(L"support", L"Support Tinycast", 0xeb51, red);
    cmd(L"about", L"About Tinycast", 0xe946, blue);
    cmd(L"quit", L"Quit Tinycast", 0xe7e8, red, L"exit");
    auto system = [&](Str id, Str title, int icon, unsigned tint, Str path = {}, Str keywords = {}) {
        catalog.emplace_back(Kind::System, id, title, path, L"System Action", keywords, icon, tint);
    };
    system(L"mic", L"Toggle Microphone Mute", 0xe74f, red);
    system(L"mute", L"Toggle Sound Mute", 0xe74f, orange);
    system(L"up", L"Volume Up", 0xe767, green);
    system(L"down", L"Volume Down", 0xe993, orange);
    system(L"play", L"Play or Pause", 0xe768, green);
    system(L"prev", L"Previous Track", 0xe892, blue);
    system(L"next", L"Next Track", 0xe893, blue);
    system(L"set-volume", L"Set Volume…", 0xe767, green, {}, L"speaker sound audio level");
    for (int level : {0, 25, 50, 75, 100})
        system(L"volume-" + to_wstring(level), L"Set Volume to " + to_wstring(level) + L"%", 0xe767, green,
               {}, L"volume " + to_wstring(level));
    system(L"lock", L"Lock Screen", 0xe72e, red, {}, L"lock computer lock pc");
    system(L"sleep", L"Sleep", 0xe708, purple, {}, L"standby suspend sleep pc sleep computer modern standby");
    system(L"hibernate", L"Hibernate", 0xe823, teal, {},
           L"hibernation hibernate pc hibernate computer suspend to disk");
    system(L"sleep-displays", L"Sleep Displays", 0xe7f4, blue, {},
           L"turn off display screen off monitor off sleep screen");
    system(L"show-screen-saver", L"Show Screen Saver", 0xe7f4, teal, {}, L"screensaver");
    system(L"log-out", L"Sign Out", 0xf3b1, orange, {}, L"log out log off signout logout logoff");
    system(L"desktop", L"Show Desktop", 0xe770, blue);
    system(L"shot", L"Take Screenshot", 0xe8b0, purple);
    system(L"task", L"Task Manager", 0xe9d9, blue, L"taskmgr.exe");
    system(L"explorer", L"File Explorer", 0xe8b7, gold, L"explorer.exe");
    system(L"recycle", L"Open Recycle Bin", 0xe74d, green, L"shell:RecycleBinFolder");
    system(L"uninstall", L"Uninstall Applications", 0xe74d, red, L"ms-settings:appsfeatures");
    system(L"shutdown", L"Shut Down", 0xe7e8, red, {}, L"shutdown power off turn off pc switch off");
    system(L"restart", L"Restart", 0xe777, orange, {}, L"reboot restart pc");
    const std::pair<Str, Str> settings[] = {{L"Windows Settings", L""},
                                            {L"Display", L"display"},
                                            {L"Bluetooth", L"bluetooth"},
                                            {L"Wi-Fi", L"network-wifi"},
                                            {L"Network & Internet", L"network"},
                                            {L"Sound", L"sound"},
                                            {L"Personalization", L"personalization"},
                                            {L"Colors", L"colors"},
                                            {L"Mouse", L"mousetouchpad"},
                                            {L"Keyboard", L"typing"},
                                            {L"Notifications", L"notifications"},
                                            {L"Windows Update", L"windowsupdate"},
                                            {L"Power & Battery", L"powersleep"},
                                            {L"Storage", L"storagesense"},
                                            {L"Printers", L"printers"},
                                            {L"Accounts", L"yourinfo"},
                                            {L"Privacy", L"privacy"},
                                            {L"Default Apps", L"defaultapps"},
                                            {L"Date & Time", L"dateandtime"},
                                            {L"Startup Apps", L"startupapps"},
                                            {L"Accessibility", L"easeofaccess"}};
    for (auto& s : settings)
        catalog.emplace_back(Kind::Setting, L"ms-settings:" + s.second, s.first, L"ms-settings:" + s.second,
                             L"System Setting", L"settings", 0xe713, 0xb7b7ba);
    if (enabled(L"windows"))
        for (int i = 0; i < 39; ++i)
            catalog.emplace_back(Kind::Window, L"window:" + to_wstring(i), windowNames[i], to_wstring(i),
                                 L"Window Management", L"snap move resize window tile", 0xe737, purple);
    linkArguments.clear();
    for (auto& r : db.query("SELECT id,kind,title,CASE WHEN kind=? THEN substr(body,1,8192) END "
                            "FROM items ORDER BY title COLLATE NOCASE",
                            {to_wstring(int(Kind::Link))})) {
        auto kind = Kind(integer(r[1]));
        if (kind == Kind::QuickAction && (!enabled(L"ai") || !enabled(L"quickActions", false))) continue;
        if (kind == Kind::Event || (kind == Kind::Script && !enabled(L"scripts", false))) continue;
        if ((kind == Kind::Room || kind == Kind::Layout) && !enabled(L"windows")) continue;
        if (kind == Kind::Link) {
            auto name = firstArgument(r[3]);
            if (!name.empty()) linkArguments.emplace(r[0], std::move(name));
        }
        auto category = group(kind);
        catalog.emplace_back(kind, r[0], r[2], L"", category.substr(0, category.size() - 1), L"",
                             kind == Kind::QuickAction ? 0xe945
                             : kind == Kind::Snippet   ? 0xe943
                             : kind == Kind::Link      ? 0xe71b
                             : kind == Kind::Script    ? 0xe756
                                                       : 0xe737,
                             kind == Kind::Snippet  ? gold
                             : kind == Kind::Link   ? blue
                             : kind == Kind::Script ? green
                                                    : purple);
    }
    if (enabled(L"apps")) catalog.insert(catalog.end(), installed.begin(), installed.end());
    const std::pair<const wchar_t*, Strings> features[] = {
        {L"ai",
         {L"ai-chat", L"ai-chat-window", L"create-quick-action", L"fix-grammar", L"rewrite", L"summarize",
          L"translate"}},
        {L"notes", {L"create-note", L"show-notes", L"search-notes"}},
        {L"calendar", {L"my-schedule", L"create-event", L"join-next-meeting"}},
        {L"windows",
         {L"capture-window-layout", L"custom-size", L"create-room", L"switch-room", L"leave-room"}},
        {L"quicklinks",
         {L"search-quicklinks", L"create-quicklink", L"import-quicklinks", L"export-quicklinks"}},
        {L"snippets", {L"create-snippet", L"search-snippets"}},
        {L"emoji", {L"search-emoji"}},
        {L"calculator", {L"calculator-history", L"currency-converter", L"refresh-rates"}},
        {L"files", {L"search-files"}}};
    for (auto& [key, ids] : features)
        if (!enabled(key)) {
            catalog.erase(std::remove_if(catalog.begin(), catalog.end(),
                                         [&](const Item& i) {
                                             return std::find(ids.begin(), ids.end(), i.id) != ids.end() ||
                                                    (i.kind == Kind::Link && Str(key) == L"quicklinks") ||
                                                    (i.kind == Kind::Snippet && Str(key) == L"snippets");
                                         }),
                          catalog.end());
        }
    if (!enabled(L"quickActions", false))
        catalog.erase(std::remove_if(catalog.begin(), catalog.end(),
                                     [](auto& i) {
                                         return i.id == L"fix-grammar" || i.id == L"rewrite" ||
                                                i.id == L"summarize" || i.id == L"translate";
                                     }),
                      catalog.end());
    cmd(L"check-updates", L"Check for Updates", 0xe895, blue);
    cmd(L"sync-now", L"Sync Now", 0xe895, teal, L"cloud onedrive");
    cmd(L"manage-extensions", L"Manage Extensions", 0xe74c, purple, L"store gallery plugins add install");
    cmd(L"manage-mcp", L"MCP Servers", 0xe945, blue);
    addUtilities();
    translate(catalog);
    registerKeys();
    configureExpansion();
}

void AppCore::loadSource() {
    source = {};
    quitTargets.clear();
    inlineQuit = false;
    if (screen == Screen::ForceQuit) loadQuitTargets();
    if (screen == Screen::ExtensionManager) extensionManager();
    if (screen == Screen::Servers) serverSettings();
    if (screen == Screen::Languages) localizeSettings();
    if (screen == Screen::Dictionary && !query.empty()) SetTimer(hwnd, timerDictionary, 140, nullptr);
    if (screen == Screen::Clipboard) source = history.list(query);
    if (screen == Screen::Emoji) {
        source = emojiData(tone);
        std::stable_sort(source.begin(), source.end(), [&](auto& a, auto& b) {
            auto& x = rank(a.id);
            auto& y = rank(b.id);
            if (x.favorite != y.favorite) return x.favorite > y.favorite;
            return x.last > y.last;
        });
    }
    if (screen == Screen::Switch) source = windows();
    if (screen == Screen::Menu) source = menus(target);
    if (screen == Screen::Timers) {
        for (auto& r : db.query("SELECT id,label,due FROM alarms ORDER BY due"))
            source.emplace_back(Kind::Alarm, r[0], r[1], r[2], L"", L"", 0xe916, orange);
        if (source.empty())
            KillTimer(hwnd, timerCountdown);
        else
            SetTimer(hwnd, timerCountdown, 1000, nullptr);
    }
    if (screen == Screen::Calc)
        for (auto& r : db.query("SELECT input,answer FROM calculations ORDER BY rowid DESC LIMIT 200"))
            source.emplace_back(Kind::History, r[0], r[0], r[1], r[1], r[1], 0xe8ef, green);
    if (screen == Screen::Notes || screen == Screen::Trash) {
        std::error_code ec;
        size_t budget = 1024 * 1024;
        fs::directory_iterator it(folder / (screen == Screen::Trash ? L"Trash" : L"Notes"), ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            auto path = it->path();
            if (path.extension() == L".md" && it->is_regular_file(ec) &&
                !(GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) {
                Str excerpt =
                    budget ? readFile(path, 262144).substr(0, std::min<size_t>(budget, 4096)) : Str();
                budget -= excerpt.size();
                source.emplace_back(Kind::Note, path.filename().wstring(), path.stem().wstring(),
                                    path.wstring(), L"Note", excerpt, 0xe70b, gold);
            }
        }
    }
    if (screen == Screen::Chats)
        for (auto& r :
             db.query("SELECT chat,substr(body,1,96) FROM messages WHERE rowid IN "
                      "(SELECT min(rowid) FROM messages GROUP BY chat) ORDER BY rowid DESC LIMIT 100"))
            source.emplace_back(Kind::Chat, r[0], r[1], L"", L"Chat", L"", 0xe8bd, purple);
    if (screen == Screen::Schedule) source = schedule();
    if (screen == Screen::Shortcuts)
        for (auto& item : catalog)
            if (int chord = rank(item.id).chord) {
                auto name = keyName(chord);
                bool bound = std::any_of(hotkeys.begin(), hotkeys.end(),
                                         [&](auto& pair) { return pair.second == item.id; });
                source.emplace_back(Kind::Option, item.id, item.title, L"Shortcut",
                                    name + (bound ? L"" : L"  •  Conflict"), name, 0xe765,
                                    bound ? blue : red);
            }
    if (screen == Screen::Widgets)
        for (auto& card : gallery()) {
            auto it = std::find(cards.begin(), cards.end(), card.id);
            source.emplace_back(Kind::Option, card.id, card.title, L"Widget",
                                it == cards.end() ? L"Add"
                                                  : L"Remove  •  " + to_wstring(it - cards.begin() + 1),
                                L"", card.icon, card.tint);
        }
    if (screen == Screen::Widgets) translate(source);
    if (screen == Screen::Settings) {
        auto option = [&](Str id, Str title, Str detail, Str section, int icon, unsigned tint = blue) {
            source.emplace_back(Kind::Option, id, title, section, detail, section, icon, tint);
        };
        auto on = [&](Str key, bool fallback = true) { return enabled(key, fallback) ? L"On" : L"Off"; };
        option(L"hotkey", L"Open Tinycast",
               testing       ? keyName(defaultChord)
               : activeChord ? keyName(activeChord)
                             : L"Choose shortcut",
               L"General", 0xe765);
        option(L"startup", L"Launch at sign-in", on(L"startup", false), L"General", 0xe7e8, green);
        option(L"theme", L"Appearance", db.get(L"theme", L"Dark"), L"General", 0xe790, purple);
        option(L"accent", L"Accent color", db.get(L"accent", L"Blue"), L"General", 0xe2b1, highlight);
        option(L"transparency", L"Background transparency", to_wstring(transparency) + L"%", L"General",
               0xe91b, highlight);
        option(L"animations", L"Opening animation", on(L"animations", false), L"General", 0xe768, highlight);
        option(L"compact", L"Window mode", compact ? L"Compact" : L"Expanded", L"General", 0xe737);
        source.back().terms += L" compact expanded " + lower(tr(L"Compact")) + L" " + lower(tr(L"Expanded"));
        option(L"size", L"Interface size", db.get(L"size", L"100") + L"%", L"General", 0xe8e9);
        option(L"widgets", L"Show widgets", on(L"widgets", false), L"General", 0xe80a, teal);
        option(L"gallery", L"Manage Widgets", to_wstring(cards.size()) + L" of 4", L"General", 0xe80a, teal);
        option(L"shortcuts", L"Assigned shortcuts", L"Manage", L"Launcher", 0xe765);
        for (auto& feature : Values{{L"ai", L"Quick AI"},
                                    {L"emoji", L"Emoji & Symbols"},
                                    {L"calendar", L"Calendar"},
                                    {L"notes", L"Notes"},
                                    {L"quicklinks", L"Quicklinks"},
                                    {L"snippets", L"Snippets"},
                                    {L"files", L"File Search"},
                                    {L"calculator", L"Calculator"}})
            option(feature.first, feature.second, on(feature.first), L"Features", 0xe713, teal);
        option(L"apps", L"Applications", on(L"apps"), L"Launcher", 0xe71d);
        option(L"hidden", L"Hidden items", L"Manage", L"Launcher", 0xe890);
        option(L"scope", L"File search folder", scope.wstring(), L"Launcher", 0xe8b7, gold);
        option(L"columns", L"Emoji grid", to_wstring(columns) + L" columns", L"Launcher", 0xe76e, orange);
        option(L"tone", L"Emoji skin tone", tone ? to_wstring(tone) : L"Default", L"Launcher", 0xe76e,
               orange);
        option(L"windows", L"Window management", on(L"windows"), L"Launcher", 0xe737, purple);
        option(L"calendarFile", L"Calendar file (.ics)", db.get(L"calendarFile", L"Choose"), L"Calendar",
               0xe787, red);
        option(L"gap", L"Window gap", to_wstring(gap) + L" px", L"Launcher", 0xe737, purple);
        option(L"clipboard", L"Clipboard history", capture ? L"On" : L"Off", L"Privacy", 0xe77f);
        option(L"expansion", L"Expand snippet keywords in Windows text boxes", on(L"expansion", false),
               L"Privacy", 0xe943, gold);
        option(L"ocr", L"Index new clipboard images with Windows OCR", on(L"ocr", false), L"Privacy", 0xe8c8);
        option(L"rememberSearches", L"Remember recent searches", on(L"rememberSearches"), L"Privacy", 0xe81c);
        option(L"clear", L"Clear unpinned clipboard history", L"Clear", L"Privacy", 0xe74d, red);
        option(L"scripts", L"Custom shell commands", on(L"scripts", false), L"Privacy", 0xe756, green);
        option(L"rates", L"Download exchange rates", on(L"rates", false), L"Privacy", 0xe8ef, green);
        option(L"consent", L"Forget allowed links", db.scalar("SELECT count(*) FROM consent") + L" saved",
               L"Privacy", 0xe74d, red);
        option(L"protocol", L"Register tinycast:// links", on(L"protocol", false), L"Privacy", 0xe71b);
        option(L"quickActions", L"Quick Actions on selected text", on(L"quickActions", false), L"Quick AI",
               0xe945, purple);
        option(L"stream", L"Stream responses", on(L"stream"), L"Quick AI", 0xe945, purple);
        option(L"endpoint", L"Chat completions URL", db.get(L"endpoint", L"Configure"), L"Quick AI", 0xe945,
               purple);
        option(L"model", L"Model", db.get(L"model", L"Configure"), L"Quick AI", 0xe945, purple);
        option(L"key", L"API key", L"Windows Credential Manager", L"Quick AI", 0xe72e, purple);
        option(L"settingsFile", L"Mirror preferences to settings.json", on(L"settingsFile", false), L"Data",
               0xe8a5, green);
        option(L"folder", L"Open Tinycast data folder", L"Open", L"Data", 0xe8b7, gold);
        integrationSettings();
        option(L"learning", L"Reset learned suggestions", L"Reset", L"Data", 0xe74d, red);
        // Keep one heading per section, preserving the order of its controls.
        static const Strings sections{L"General",    L"Launcher", L"Features", L"Privacy",
                                      L"Quick AI",   L"MCP",      L"Calendar", L"Extensions",
                                      L"Cloud Sync", L"Updates",  L"Data"};
        std::stable_sort(source.begin(), source.end(), [](const Item& left, const Item& right) {
            return std::find(sections.begin(), sections.end(), left.value) <
                   std::find(sections.begin(), sections.end(), right.value);
        });
        translate(source);
    }
}
}

namespace tc {
const Item* AppCore::current() const {
    return selected >= 0 && selected < int(rows.size()) ? &rows[selected].item : nullptr;
}
bool AppCore::splitView() const {
    return (screen == Screen::Extension && !extensions.grid) || screen == Screen::Dictionary ||
           screen == Screen::Clipboard || screen == Screen::Notes || screen == Screen::Trash ||
           screen == Screen::Snippets || screen == Screen::Scripts || screen == Screen::Links ||
           screen == Screen::Files;
}
void AppCore::filter() {
    closeLook();
    hover = -1;
    rows.clear();
    currencyCard.reset();
    auto original = trim(query);
    auto q = lower(original);
    auto add = [&](const Item& item, const Str& heading) {
        rows.push_back({item, !rows.empty() && heading == rows.back().heading ? L"" : heading});
    };
    Str last;
    auto append = [&](const Item& item, const Str& label) {
        add(item, label == last ? L"" : label);
        last = label;
    };
    bool direct = screen == Screen::Home && q.rfind(L"kill ", 0) == 0 &&
                  !rank(L"force-quit").hidden && available(L"force-quit");
    if (inlineQuit && !direct) loadSource();
    if (direct) {
        // Keep the displayed process identities stable while the user narrows the search.
        if (!inlineQuit) loadQuitTargets();
        inlineQuit = true;
        auto term = trim(View(q).substr(5));
        bool exact = false;
        for (const auto& app : source) {
            auto exe = fs::path(lower(app.value));
            auto stem = exe.stem().wstring();
            bool match = term == app.id || term == app.name || term == stem || term == exe.filename().wstring();
            if (match && !exact) {
                rows.clear();
                last.clear();
                exact = true;
            }
            if (match || (!exact && (app.name.find(term) != Str::npos || stem.find(term) != Str::npos)))
                append(app, !quitTargets.at(app.id).app.window ? L"Background Processes"
                            : app.tint == red ? L"Not Responding" : L"Force Quit Applications");
        }
    } else if (fileTerm()) {
        for (auto& e : found) append(e, L"Files & Folders");
    } else if (screen == Screen::Home) {
        if (!meetings.empty() && q.empty()) {
            Items upcoming;
            addMeetings(upcoming, true);
            for (auto& meeting : upcoming) append(meeting, L"Up Next");
        }
        if (q.rfind(L"timer ", 0) == 0 || q.rfind(L"remind me ", 0) == 0) {
            if (auto alarm = countdown(original)) {
                auto title = alarm->label.empty() ? tr(L"Start Timer") : alarm->label;
                auto due = when(L"%H:%M:%S", time(nullptr) + alarm->seconds);
                append(Item(Kind::Timer, L"new-timer", title, original, tr(L"Ends at") + L" " + due, L"",
                            0xe916, orange),
                       L"Timers");
            }
        }
        if (available(L"calculator-history")) {
            auto answer = evaluate(q, rates, time(nullptr), homeCurrency);
            if (!answer) answer = clockResult(q);
            if (answer && !answer->currencyFrom.empty()) {
                scheduleRates();
                if (answer->text.empty()) {
                    Str label = !ratesEnabled ? L"Enable Currency Conversion"
                                : rateJob.valid() ? L"Downloading exchange rates…"
                                : rateFailed ? L"Retry Exchange Rate Download"
                                             : L"Rate Unavailable · Refresh";
                    add(Item(Kind::Fallback, L"rates", label, L"",
                             answer->currencyFrom + L" → " + answer->unit, L"", 0xe8ef, green), L"");
                } else {
                    auto locale = utf8(language.code);
                    currencyCard = CurrencyCard{
                        currencyLabel(answer->sourceAmount, answer->currencyFrom, locale),
                        currencyLabel(answer->text, answer->unit, locale), rateTime,
                        rateFailed || rateJob.valid() || rateDate.empty()};
                    currencyCard->updateCaption(language, time(nullptr));
                    add(Item(Kind::Calculation, L"currency", query, answer->text, answer->unit,
                             answer->currencyFrom), L"Calculator");
                }
            } else if (answer)
                add(Item(Kind::Calculation, L"answer", query, answer->text, answer->unit), L"");
            else if (auto rgb = color(q)) {
                bool reverse = q.rfind(L"rgb(", 0) == 0;
                wchar_t hex[10]{};
                swprintf_s(hex, L"#%06X", *rgb);
                add(Item(Kind::Color, L"color", query, reverse ? Str(hex) : colorText(*rgb),
                         reverse ? L"Hex" : L"RGB", L"", 0, *rgb),
                    L"");
            }
        }
        std::optional<Item> shortcut;
        auto space = q.find(L' ');
        if (space == 1 || space == 2) {
            auto prefix = q.substr(0, space);
            if ((prefix == L"g" || prefix == L"gh" || prefix == L"yt") && available(L"search-quicklinks")) {
                auto term = trim(View(original).substr(space + 1));
                auto site = prefix == L"g" ? L"Google" : prefix == L"gh" ? L"GitHub" : L"YouTube";
                auto url = prefix == L"g"    ? L"https://www.google.com/search?q="
                           : prefix == L"gh" ? L"https://github.com/search?q="
                                             : L"https://www.youtube.com/results?search_query=";
                shortcut.emplace(Kind::Fallback, L"web:" + prefix, tr(L"Search") + L" " + site,
                                 url + encode(term), term, L"", 0xe721, blue);
            }
        }
        auto argumentStart = [&](const Item& item, const Str& alias) -> size_t {
            if (item.id != L"force-quit" && !item.isUtility() &&
                (item.kind != Kind::Link || !linkArguments.count(item.id)))
                return 0;
            auto prefix = [&](const Str& name) -> size_t {
                return !name.empty() && q.size() > name.size() && q[name.size()] == L' ' &&
                               q.compare(0, name.size(), name) == 0
                           ? name.size() + 1
                           : 0;
            };
            if (item.id == L"force-quit") {
                if (item.name.rfind(q, 0) == 0) return 0;
                return std::max({prefix(L"force quit"), prefix(L"end task"),
                                 prefix(item.name), prefix(alias)});
            }
            if (item.isUtility()) {
                if (item.id == L"uuid") return 0;
                return std::max({prefix(alias), prefix(item.name), prefix(item.id)});
            }
            return std::max(prefix(alias), prefix(item.name));
        };
        std::vector<std::pair<int, const Item*>> matches;
        std::vector<const Item*> favorites, suggestions;
        bool checkTypos = q.size() >= 4 && q.size() <= 48 && space == Str::npos;
        for (auto& e : catalog) {
            auto& r = rank(e.id);
            if (r.hidden) continue;
            if (q.empty()) {
                if (r.favorite)
                    favorites.push_back(&e);
                else {
                    if (r.count || (e.kind == Kind::Command && suggestions.size() < 5))
                        suggestions.push_back(&e);
                    matches.emplace_back(e.kind == Kind::App ? -1 : int(e.kind), &e);
                }
            } else {
                int score = e.match(q, r.alias);
                if (e.id == L"force-quit" && (q == L"kill" || q == L"force quit" || q == L"end task"))
                    score = std::max(score, 99000);
                if (e.isUtility() && q == e.id) score = std::max(score, 99000);
                if (shortcut && (q.compare(0, space, r.alias) == 0 || q.compare(0, space, e.name) == 0 ||
                                 score >= 100000))
                    shortcut.reset();
                if (checkTypos && score < 62000 &&
                    (e.kind == Kind::App || e.kind == Kind::Command || e.kind == Kind::Link) &&
                    nearWord(q, e.name))
                    score = 61000 - int(std::min<size_t>(e.name.size(), 500));
                if (auto start = argumentStart(e, r.alias); start && score < 100000)
                    score = (e.isUtility() ? 90000 : 95000) + int(std::min<size_t>(start, 4096));
                if (e.kind == Kind::System &&
                    (q == e.name || q == e.id || (e.id == L"restart" && q == L"reboot") ||
                     (e.id == L"log-out" &&
                      (q == L"logout" || q == L"log out" || q == L"logoff" || q == L"sign out"))))
                    score = std::max(score, 101000);
                if (score >= 0)
                    matches.emplace_back(-score - (r.favorite ? 80 : 0) - std::min(r.count, 60), &e);
            }
        }
        if (q.empty()) {
            std::sort(favorites.begin(), favorites.end(),
                      [&](auto a, auto b) { return rank(a->id).favorite < rank(b->id).favorite; });
            for (auto e : favorites) append(*e, L"Favorites");
            std::stable_sort(suggestions.begin(), suggestions.end(), [&](auto a, auto b) {
                auto& x = rank(a->id);
                auto& y = rank(b->id);
                return x.last + std::min(x.count, 20) * 3600 > y.last + std::min(y.count, 20) * 3600;
            });
            if (suggestions.size() > 5) suggestions.resize(5);
            for (auto e : suggestions) append(*e, L"Suggestions");
        }
        std::stable_sort(matches.begin(), matches.end(), [](auto& a, auto& b) { return a.first < b.first; });
        if (shortcut) append(*shortcut, L"Quicklinks");
        for (auto& match : matches) {
            auto e = match.second;
            if (std::find(suggestions.begin(), suggestions.end(), e) != suggestions.end()) continue;
            append(*e, q.empty() ? group(e->kind) : L"Results");
            if (e->id == L"force-quit" && q != e->name && q != rank(e->id).alias) {
                if (auto start = argumentStart(*e, rank(e->id).alias))
                    rows.back().item.detail = rows.back().item.value = trim(View(original).substr(start));
            }
            if (e->isUtility() && q != e->name && q != rank(e->id).alias) {
                if (auto start = argumentStart(*e, rank(e->id).alias))
                    fillUtility(rows.back().item, trim(View(original).substr(start)));
            }
            if (e->kind == Kind::Link && q != e->name && q != rank(e->id).alias) {
                if (auto start = argumentStart(*e, rank(e->id).alias))
                    rows.back().item.value = trim(View(original).substr(start));
            }
        }
        if (!q.empty()) {
            if (!meetings.empty()) {
                Items upcoming;
                addMeetings(upcoming, false);
                for (auto& meeting : upcoming) append(meeting, L"Calendar");
            }
            if (q.rfind(L"https://", 0) == 0 || q.rfind(L"http://", 0) == 0 ||
                (q.find(L'.') != Str::npos && q.find(L' ') == Str::npos && iswalpha(q[0]))) {
                auto url = q.find(L"://") == Str::npos ? L"https://" + trim(query) : trim(query);
                append(Item(Kind::Fallback, L"open", L"Open in Browser", url, query, L"", 0xe774),
                       L"Fallbacks");
            }
            append(Item(Kind::Fallback, L"web", L"Search the Web",
                        L"https://www.google.com/search?q=" + encode(query), query, L"", 0xe721),
                   L"Fallbacks");
            if (available(L"search-files"))
                append(Item(Kind::Fallback, L"file", L"Search Files", query, query, L"", 0xe8b7, gold),
                       L"Fallbacks");
            if (!rank(L"define").hidden)
                append(Item(Kind::Fallback, L"define", L"Define Word", query, query, L"", 0xe82d, gold),
                       L"Fallbacks");
        }
    } else if (screen == Screen::ForceQuit) {
        for (auto& app : source)
            if (app.match(q) >= 0)
                append(app, !quitTargets.at(app.id).app.window ? L"Background Processes"
                            : app.tint == red ? L"Not Responding" : L"Running Applications");
    } else if (screen == Screen::Extension) {
        for (auto& item : extensions.items)
            if (extensions.remoteSearch || item.match(q) >= 0) append(item, extensions.title);
    } else if (screen == Screen::Dictionary) {
        for (auto& e : source) append(e, e.detail);
    } else if (screen == Screen::ExtensionManager && !q.empty()) {
        std::vector<std::pair<int, const Item*>> matches;
        for (auto& item : source) {
            auto score = item.match(q);
            if (score >= 0) matches.emplace_back(score, &item);
        }
        std::stable_sort(matches.begin(), matches.end(), [](auto& a, auto& b) { return a.first > b.first; });
        for (auto& match : matches) append(*match.second, L"Results");
    } else if (screen == Screen::Hidden || screen == Screen::Notes || screen == Screen::Calc ||
               screen == Screen::Clipboard || screen == Screen::Emoji || screen == Screen::Switch ||
               screen == Screen::Menu || screen == Screen::Settings || screen == Screen::Schedule ||
               screen == Screen::Widgets || screen == Screen::Shortcuts || screen == Screen::Trash ||
               screen == Screen::Servers || screen == Screen::Languages || screen == Screen::Chats ||
               screen == Screen::Timers || screen == Screen::ExtensionManager) {
        auto& items = screen == Screen::Hidden ? catalog : source;
        for (auto& e : items) {
            if (screen == Screen::Hidden && !rank(e.id).hidden) continue;
            if (screen != Screen::Clipboard && e.match(q) < 0) continue;
            Str section;
            if (screen == Screen::Clipboard) {
                if ((clipFilter == 1 && e.kind != Kind::Text) || (clipFilter == 2 && e.kind != Kind::Image) ||
                    (clipFilter == 3 && e.kind != Kind::FileClip) || (clipFilter == 4 && e.value != L"1"))
                    continue;
                section = e.value == L"1" ? L"Pinned" : L"History";
            }
            if (screen == Screen::Emoji)
                section = !q.empty()            ? L"Results"
                          : rank(e.id).favorite ? L"Pinned"
                          : rank(e.id).last     ? L"Frequently Used"
                                                : e.detail;
            if (screen == Screen::Timers) section = L"Timers";
            if (screen == Screen::Settings || screen == Screen::ExtensionManager) section = e.value;
            append(e, section);
        }
    } else {
        for (auto& e : catalog)
            if (belongs(screen, e.kind) && e.match(q, rank(e.id).alias) >= 0) append(e, group(e.kind));
    }
    selected = inlineQuit && rows.size() > 1 ? -1 : 0;
    offset = 0;
    layoutRows();
    updatePreview();
}
void AppCore::updatePreview() {
    auto item = current();
    if (!item || !splitView() || item->id != previewId) {
        previewBlock = {};
        previewScroll = previewMax = 0;
    }
    if (!item || !splitView()) {
        previewId.clear();
        preview.clear();
        bitmap = {};
        return;
    }
    if (item->id == previewId) return;
    previewId = item->id;
    bitmap = {};
    // Bound the DirectWrite layout. Fetch only the selected item's prefix plus one
    // character to distinguish an exact fit from a longer document.
    constexpr size_t limit = 16384;
    Str sample = to_wstring(limit + 1);
    if (screen == Screen::Extension || screen == Screen::Dictionary)
        preview = item->value.substr(0, limit + 1);
    else if (screen == Screen::Clipboard) {
        if (item->kind == Kind::Image) {
            bitmap = history.preview(item->id);
            preview = item->title;
        } else
            preview =
                history.db.scalar("SELECT substr(body,1,?) FROM clips WHERE rowid=?", {sample, item->id});
    } else if (screen == Screen::Notes || screen == Screen::Trash)
        preview = readFile(item->value).substr(0, limit + 1);
    else if (screen == Screen::Files)
        preview = item->value;
    else
        preview = db.scalar("SELECT substr(body,1,?) FROM items WHERE id=?", {sample, item->id});
    if (preview.size() > limit) {
        preview.resize(limit);
        if (IS_HIGH_SURROGATE(preview.back())) preview.pop_back();
        preview += L"…";
    }
}
void AppCore::changed() {
    if (action >= 0) {
        searchActions();
        return;
    }
    if (animationStart && canvas) {
        KillTimer(hwnd, timerFade);
        animationStart = 0;
        canvas->opacity = 255;
    }
    historyPosition = -1;
    widget = -1;
    query = textOf(edit);
    if (screen == Screen::Extension && extensions.remoteSearch) SetTimer(hwnd, timerExtSearch, 160, nullptr);
    if (screen == Screen::Prompt || screen == Screen::Confirm || screen == Screen::Chat) {
        draw();
        return;
    }
    if (screen == Screen::Dictionary) {
        KillTimer(hwnd, timerDictionary);
        loadSource();
    }
    if (screen == Screen::Clipboard) loadSource();
    if (auto term = fileTerm()) {
        ++serial;
        found.clear();
        pendingFiles = !term->empty();
        KillTimer(hwnd, timerFiles);
        if (pendingFiles && !testing) SetTimer(hwnd, timerFiles, fileIndex ? 70 : 150, nullptr);
    } else if (pendingFiles || fileIndex)
        stopFiles();
    filter();
    if (compact && screen == Screen::Home && collapsed() != (panelHeight < Theme::height)) resize();
    draw();
}
void AppCore::setQuery(const Str& text) {
    muted = true;
    SetWindowTextW(edit, text.c_str());
    SendMessageW(edit, EM_SETSEL, text.size(), text.size());
    muted = false;
    query = text;
}
void AppCore::navigate(Screen next, const Str& input, bool remember) {
    if (screen == Screen::Extension && next != Screen::Extension && next != Screen::Prompt &&
        next != Screen::Confirm) {
        stopExtension();
        remember = false;
    }
    if (remember) {
        if (backStack.size() == 32) backStack.erase(backStack.begin());
        backStack.push_back({screen, query, selected});
    }
    historyPosition = -1;
    allActions.clear();
    options.clear();
    widget = choice = -1;
    if (screen == Screen::Clipboard) ocrDestination.clear();
    bool keepResults = next == Screen::Files && screen == Screen::Home && fileIndex && !pendingFiles &&
                       !found.empty() && fileTerm() == input;
    if ((pendingFiles || fileIndex) && next != Screen::Files) stopFiles();
    actions.clear();
    action = -1;
    hover = -1;
    notice.clear();
    previewId.clear();
    if (next != Screen::Prompt) secretField = false;
    if (next != Screen::Prompt && next != Screen::Confirm) submit = {};
    KillTimer(hwnd, timerCountdown);
    screen = next;
    if (screen == Screen::Extension && extensions.live) PostMessageW(hwnd, extFrameEvent, 0, 0);
    if (next == Screen::Clipboard) clipFilter = 0;
    SendMessageW(edit, EM_SETPASSWORDCHAR, secretField ? 0x2022 : 0, 0);
    setQuery(input);
    loadSource();
    if (keepResults) {
        layoutRows();
        updatePreview();
        resize();
        draw();
        return;
    }
    if (fileTerm()) {
        resize();
        changed();
        return;
    }
    filter();
    resize();
    draw();
}
void AppCore::back() {
    if (extensions.live && !extensions.pendingReply.empty()) {
        extensions.live->send(extensions.pendingReply);
        extensions.pendingReply.clear();
    }
    if (pendingTool) {
        pendingTool->respond(false);
        pendingTool.reset();
    }
    if (action < 0 && screen == Screen::Extension) stopExtension();
    if (action >= 0) {
        closeActions();
        if (screen == Screen::Clipboard) {
            loadSource();
            filter();
        }
        draw();
        return;
    }
    if (backStack.empty()) {
        hide();
        return;
    }
    auto point = backStack.back();
    backStack.pop_back();
    navigate(point.screen, point.query, false);
    select(point.selected);
}
void AppCore::select(int index, bool reveal) {
    if (rows.empty()) return;
    if (inlineQuit && index < 0) return;
    bool followLook = looking && index != selected;
    if (followLook) closeLook();
    selected = std::clamp(index, 0, int(rows.size()) - 1);
    auto& row = rows[selected];
    if (!ocrDestination.empty() && ocrDestination != row.item.id) ocrDestination.clear();
    if (reveal) {
        float height = listBottom() - listTop();
        if (row.y < offset || !selected) offset = std::max(0.f, row.y - 22);
        if (row.y + row.height > offset + height) offset = row.y + row.height - height;
    }
    updatePreview();
    extensionSelect();
    if (followLook && current() && current()->kind == Kind::File)
        startLook();
    else
        draw();
}
void AppCore::refresh() {
    queueSync();
    mirrorChanged();
    int index = selected;
    readSettings();
    buildCatalog();
    previewId.clear();
    loadSource();
    filter();
    resize();
    select(index);
    draw();
}
}
