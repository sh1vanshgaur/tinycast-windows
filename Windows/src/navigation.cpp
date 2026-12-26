#include "core.h"

namespace tc {
bool AppCore::available(const Str& id) const {
    return std::any_of(catalog.begin(), catalog.end(), [&](auto& i) { return i.id == id; });
}

void AppCore::ring(bool backwards) {
    if (screen == Screen::Home && fileTerm()) {
        openFileSearch();
        return;
    }
    std::vector<Screen> route{Screen::Home};
    if (available(L"ai-chat")) route.push_back(Screen::Chat);
    if (capture) route.push_back(Screen::Clipboard);
    auto here = std::find(route.begin(), route.end(), screen);
    if (here == route.end() || route.size() == 1) return;
    auto next = route[(size_t(here - route.begin()) + (backwards ? route.size() - 1 : 1)) % route.size()];
    Str term = screen == Screen::Chat ? Str{} : query;
    if (next == Screen::Home) {
        backStack.clear();
        navigate(next, term, false);
    } else if (next == Screen::Chat) {
        bool send = screen == Screen::Home;
        command(L"ai-chat");
        if (screen == Screen::Chat && !term.empty()) {
            if (send)
                ask(term);
            else {
                setQuery(term);
                draw();
            }
        }
    } else
        navigate(next, term);
}
void AppCore::reorder(int direction) {
    if (!current() || !rank(current()->id).favorite) return;
    Str id = current()->id;
    std::vector<Str> pins;
    for (auto& item : catalog)
        if (rank(item.id).favorite && !rank(item.id).hidden) pins.push_back(item.id);
    std::sort(pins.begin(), pins.end(),
              [this](auto& a, auto& b) { return rank(a).favorite < rank(b).favorite; });
    auto from = std::find(pins.begin(), pins.end(), id);
    auto to = int(from - pins.begin()) + direction;
    if (from == pins.end() || to < 0 || to >= int(pins.size())) return;
    auto other = pins[to];
    db.exec("UPDATE ranking SET fav=CASE WHEN id=?1 THEN ?3 ELSE ?4 END WHERE id IN (?1,?2)",
            {id, other, to_wstring(rank(other).favorite), to_wstring(rank(id).favorite)});
    refresh();
    for (size_t i = 0; i < rows.size(); i++)
        if (rows[i].item.id == id) {
            select(int(i));
            break;
        }
}
void AppCore::selectOption(int direction) {
    if (options.empty()) return;
    choice = (choice + int(options.size()) + direction) % int(options.size());
    setQuery(options[choice]);
    draw();
}

const std::vector<Card>& gallery() {
    static const std::vector<Card> data{
        {L"clock", L"Date & Time", L"ms-settings:dateandtime", 0xe823, Theme::blue},
        {L"battery", L"Battery", L"ms-settings:powersleep", 0xe850, Theme::green},
        {L"notes", L"Notes", L"search-notes", 0xe70b, Theme::gold},
        {L"clipboard", L"Clipboard", L"clipboard-history", 0xe77f, Theme::purple},
        {L"memory", L"Memory Usage", L"task", 0xe950, Theme::teal},
        {L"agenda", L"Agenda", L"my-schedule", 0xe787, Theme::red},
        {L"chats", L"AI Chat Sessions", L"ai-chat-window", 0xe945, Theme::purple},
        {L"math", L"Calculator", L"calculator-history", 0xe8ef, Theme::green},
        {L"drive", L"Storage", L"ms-settings:storagesense", 0xe7f1, Theme::blue},
        {L"media", L"Media Playback", L"play", 0xe768, Theme::orange},
        {L"utc", L"UTC", L"ms-settings:dateandtime", 0xe909, Theme::teal}};
    return data;
}
void AppCore::activateCard(int index) {
    if (index < 0 || index >= int(cards.size())) return;
    for (auto& card : gallery())
        if (card.id == cards[index]) {
            run(card.command);
            return;
        }
}
void AppCore::updateCards() {
    cardValues.clear();
    if (!widgets) return;
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof memory;
    if (GlobalMemoryStatusEx(&memory))
        cardValues[L"memory"] = to_wstring(memory.dwMemoryLoad) + tr(L"% used");
    if (std::find(cards.begin(), cards.end(), L"drive") != cards.end()) {
        ULARGE_INTEGER freeSpace{};
        wchar_t dir[MAX_PATH]{};
        GetWindowsDirectoryW(dir, MAX_PATH);
        if (GetDiskFreeSpaceExW(dir, &freeSpace, nullptr, nullptr))
            cardValues[L"drive"] = to_wstring(freeSpace.QuadPart >> 30) + L" GB free";
    }
    SYSTEM_POWER_STATUS power{};
    if (GetSystemPowerStatus(&power))
        cardValues[L"battery"] =
            power.BatteryLifePercent <= 100 ? to_wstring(power.BatteryLifePercent) + L"%" : L"AC Power";
    cardValues[L"clock"] = when(L"%H:%M");
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    wchar_t clock[12]{};
    swprintf_s(clock, L"%02u:%02u", utc.wHour, utc.wMinute);
    cardValues[L"utc"] = clock;
    cardValues[L"media"] = L"Play / Pause";
    cardValues[L"notes"] = fs::path(db.get(L"lastNote", L"Search Notes")).stem().wstring();
    auto clips = history.db.scalar("SELECT count(*) FROM clips");
    cardValues[L"clipboard"] = capture ? clips + tr(clips == L"1" ? L" item" : L" items") : L"Off";
    cardValues[L"agenda"] = L"No events";
    if (enabled(L"calendar") && std::find(cards.begin(), cards.end(), L"agenda") != cards.end()) {
        auto now = when(L"%Y-%m-%d %H:%M");
        for (auto& entry : schedule())
            if (entry.title >= now && entry.title.size() > 11) {
                cardValues[L"agenda"] = entry.title.substr(11);
                break;
            }
    }
    cardValues[L"chats"] =
        db.scalar("SELECT substr(body,1,48) FROM messages WHERE role='user' ORDER BY rowid DESC LIMIT 1", {},
                  L"Chat History");
    cardValues[L"math"] =
        db.scalar("SELECT answer FROM calculations ORDER BY rowid DESC LIMIT 1", {}, L"History");
}
}
