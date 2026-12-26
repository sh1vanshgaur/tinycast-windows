#include "core.h"
#include <numeric>
#include <shellapi.h>

namespace tc {
namespace {
bool isoTime(Str raw, tm& value) {
    if (raw.size() == 8) raw += L"T000000";
    if (raw.size() == 16 && raw.back() == L'Z') raw.pop_back();
    if (raw.size() != 15 || raw[8] != L'T') return false;
    for (size_t i = 0; i < raw.size(); i++)
        if (i != 8 && !iswdigit(raw[i])) return false;
    value.tm_year = integer(raw.substr(0, 4)) - 1900;
    value.tm_mon = integer(raw.substr(4, 2)) - 1;
    value.tm_mday = integer(raw.substr(6, 2));
    value.tm_hour = integer(raw.substr(9, 2));
    value.tm_min = integer(raw.substr(11, 2));
    value.tm_sec = integer(raw.substr(13, 2));
    value.tm_isdst = -1;
    auto before = value;
    auto test = _mkgmtime(&before);
    return test >= 0 && before.tm_year == value.tm_year && before.tm_mon == value.tm_mon &&
           before.tm_mday == value.tm_mday && before.tm_hour == value.tm_hour &&
           before.tm_min == value.tm_min;
}
Str meetingURL(const Str& text) {
    size_t p = lower(text).find(L"https://");
    if (p == Str::npos) return {};
    auto link = text.substr(p, text.find_first_of(L" \t\r\n<>\"\\", p) - p);
    if (link.size() > 2048 || link.size() <= 8) return {};
    return link;
}
void occurrences(Items& events, Values& fields, time_t now) {
    if (fields[L"STATUS"] == L"CANCELLED") return;
    tm value{};
    auto raw = fields[L"DTSTART"];
    if (!isoTime(raw, value)) return;
    bool utc = raw.back() == L'Z';
    auto name = fields[L"SUMMARY"].substr(0, 256);
    if (name.empty()) name = L"Untitled";
    Str url;
    for (auto key : {L"X-MICROSOFT-SKYPETEAMSMEETINGURL", L"LOCATION", L"URL", L"DESCRIPTION"}) {
        url = meetingURL(fields[key]);
        if (!url.empty()) break;
    }
    Values rule;
    if (fields.count(L"RRULE"))
        for (auto& pair : split(fields[L"RRULE"], L';')) {
            auto sep = pair.find(L'=');
            if (sep != Str::npos) rule[pair.substr(0, sep)] = pair.substr(sep + 1);
        }
    auto freq = rule[L"FREQ"];
    int step = freq == L"DAILY" ? 1 : freq == L"WEEKLY" ? 7 : 0;
    bool weekdays = (step == 7 || step == 1) && rule.count(L"BYDAY");
    if (rule.count(L"BYMONTHDAY")) step = 0;
    step *= std::clamp(integer(rule[L"INTERVAL"], 1), 1, 365);
    int count = step ? std::clamp(integer(rule[L"COUNT"], 100000), 1, 100000) : 1;
    time_t last = now + 90 * 86400;
    tm until{};
    if (isoTime(rule[L"UNTIL"], until))
        last = std::min(last, rule[L"UNTIL"].back() == L'Z' ? _mkgmtime(&until) : mktime(&until));
    auto convert = [&](tm date) {
        if (!fields[L"zone"].empty()) return inZone(fields[L"zone"], date);
        return utc ? _mkgmtime(&date) : mktime(&date);
    };
    auto start = convert(value);
    if (start < 0 || start > last) return;
    int begin = step ? std::max(0, int((now - start) / (86400LL * step)) - 2) : 0;
    std::set<time_t> excluded;
    for (auto& text : split(fields[L"EXDATE"], L',')) {
        tm date{};
        if (isoTime(text, date)) excluded.insert(text.back() == L'Z' ? _mkgmtime(&date) : convert(date));
    }
    auto add = [&](time_t instant) {
        if (excluded.count(instant) || instant < now - 86400 || instant > last) return;
        auto title = when(L"%Y-%m-%d %H:%M ", instant) + replace(name, L"\\,", L",");
        events.emplace_back(Kind::Event, L"ics:" + to_wstring(events.size()), title, url,
                            url.empty() ? L"Calendar" : L"Meeting", url, 0xe787, Theme::red);
    };
    if (weekdays && step > 0) {
        auto days = split(rule[L"BYDAY"], L',');
        static const Strings names{L"SU", L"MO", L"TU", L"WE", L"TH", L"FR", L"SA"};
        tm wall = value;
        auto base = _mkgmtime(&wall);
        int monday = (wall.tm_wday + 6) % 7;
        int interval = freq == L"WEEKLY" ? step / 7 : step;
        int cycle = freq == L"WEEKLY" ? interval * 7 : std::lcm(interval, 7);
        auto matches = [&](int day) {
            auto dayName = names[(wall.tm_wday + day) % 7];
            return std::find(days.begin(), days.end(), dayName) != days.end() &&
                   (freq == L"WEEKLY" ? ((day + monday) / 7) % interval == 0 : day % interval == 0);
        };
        int first = std::max(0, int((now - start) / 86400) - 3);
        int perCycle = 0;
        for (int i = 0; i < cycle; i++)
            if (matches(i)) perCycle++;
        int n = perCycle * (first / cycle);
        for (int i = first - first % cycle; i <= first + 96 && n < count && events.size() < 2048; ++i) {
            if (!matches(i)) continue;
            ++n;
            if (i < first) continue;
            tm date{};
            auto t = base + 86400LL * i;
            if (gmtime_s(&date, &t)) continue;
            date.tm_isdst = -1;
            add(convert(date));
        }
        return;
    }
    for (int i = begin; i < count && events.size() < 2048; ++i) {
        auto date = value;
        date.tm_mday += step * i;
        date.tm_isdst = -1;
        auto instant = convert(date);
        if (instant < 0 || instant > last) break;
        add(instant);
    }
}
}
Items calendarFile(const fs::path& path, time_t now) { return calendarText(readFile(path, 4194304), now); }
Items calendarText(Str input, time_t now) {
    Items events;
    if (input.find(L"BEGIN:VCALENDAR") == Str::npos) return events;
    input = replace(replace(replace(input, L"\r\n", L"\n"), L"\n ", L""), L"\n\t", L"");
    Values fields;
    bool active = false;
    size_t pos = 0;
    while (pos < input.size() && events.size() < 2048) {
        auto end = std::min(input.size(), input.find(L'\n', pos));
        auto line = input.substr(pos, end - pos);
        pos = end + 1;
        if (line == L"BEGIN:VEVENT") {
            fields.clear();
            active = true;
            continue;
        }
        if (!active) continue;
        if (line == L"END:VEVENT") {
            occurrences(events, fields, now);
            active = false;
            continue;
        }
        auto colon = line.find(L':');
        if (colon == Str::npos) continue;
        auto key = line.substr(0, std::min(colon, line.find(L';')));
        if (key == L"DTSTART" && line.substr(0, colon).find(L"TZID=") != Str::npos)
            fields[L"zone"] = line.substr(0, colon).substr(line.find(L"TZID=") + 5);
        if (key == L"EXDATE" && fields.count(key))
            fields[key] += L"," + line.substr(colon + 1);
        else if (fields.size() < 64 && key.size() < 64)
            fields[key] = line.substr(colon + 1);
    }
    return events;
}
Items AppCore::schedule() {
    Items out = agenda;
    for (auto& r : db.query("SELECT id,title,body FROM items WHERE kind=? ORDER BY title LIMIT 2048",
                            {to_wstring(int(Kind::Event))}))
        out.emplace_back(Kind::Event, r[0], r[1], r[2], L"Event", r[2], 0xe787, Theme::red);
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.title < b.title; });
    return out;
}
void AppCore::readAgenda() {
    // An explicit refresh supersedes any queued change from the previous file.
    KillTimer(hwnd, timerCalendarReload);
    bool active = enabled(L"calendar");
    auto path = active ? db.get(L"calendarFile") : Str{};
    auto url = active ? db.get(L"calendarURL") : Str{};
    bool outlook = active && enabled(L"outlook", false) && !testing && !desktopTest;
    Str sources = path + url + (outlook ? L"|outlook" : L"");
    if (sources != agendaPath) {
        agenda.clear();
        meetings.clear();
    }
    agendaPath = sources;
    calendarWatch.reset();
    if (!path.empty()) {
        calendarWatch = std::make_unique<DirectoryWatch>();
        calendarWatch->open(fs::path(path).parent_path(), hwnd, calendarWatchEvent);
    }
    if (sources.empty()) {
        KillTimer(hwnd, timerAgenda);
        agendaPending = false;
        if (active) calendarTick(time(nullptr));
        return;
    }
    if (url.empty() && !outlook && calendarWatch && calendarWatch->wait)
        KillTimer(hwnd, timerAgenda);
    else
        SetTimer(hwnd, timerAgenda, url.empty() ? 60000 : 300000, nullptr);
    if (agendaJob.valid()) {
        agendaPending = true;
        return;
    }
    agendaPending = false;
    agendaJob = std::async(std::launch::async, [path, url, outlook, w = hwnd] {
        auto now = time(nullptr);
        Items events;
        auto merge = [&](Items batch) {
            for (auto& event : batch) {
                if (events.size() >= 4096) break;
                event.id = L"ics:" + to_wstring(events.size());
                events.push_back(std::move(event));
            }
        };
        if (!path.empty()) merge(calendarFile(path, now));
        if (!url.empty()) {
            auto response = fetch(url, {}, {}, 4194304);
            if (response.status == 200) merge(calendarText(wide(response.body), now));
        }
        if (outlook) merge(outlookEvents(now));
        PostMessageW(w, agendaEvent, 0, 0);
        return events;
    });
}
namespace {
bool trustedMeeting(const Str& url) {
    auto folded = lower(url);
    if (folded.rfind(L"https://", 0) != 0 || !validEndpoint(url)) return false;
    auto host = folded.substr(8, folded.find_first_of(L"/?#", 8) - 8);
    if (host == L"meet.google.com" || host == L"teams.microsoft.com" || host == L"teams.live.com" ||
        host == L"teams.cloud.microsoft" || host == L"zoom.us")
        return true;
    for (Str domain : {L".zoom.us", L".webex.com"})
        if (host.size() > domain.size() &&
            host.compare(host.size() - domain.size(), domain.size(), domain) == 0)
            return true;
    return false;
}
}
void AppCore::calendarTick(time_t now) {
    if (!enabled(L"calendar")) {
        meetings.clear();
        return;
    }
    meetings = schedule();
    if (!meetings.empty())
        SetTimer(hwnd, timerMeeting, DWORD(60 - now % 60) * 1000, nullptr);
    else
        KillTimer(hwnd, timerMeeting);
    Str upcoming;
    auto currentMinute = when(L"%Y-%m-%d %H:%M", now);
    auto lead = std::clamp(integer(db.get(L"joinLead"), 1), 0, 10);
    auto threshold = when(L"%Y-%m-%d %H:%M", now + lead * 60);
    auto cutoff = when(L"%Y-%m-%d %H:%M", now - 60);
    while (!joined.empty() && joined.begin()->substr(0, 16) < cutoff) joined.erase(joined.begin());
    bool automatic = enabled(L"autoJoin", false) && armed && now >= armed;
    for (auto& item : meetings) {
        auto timestamp = item.title.substr(0, 16);
        if (timestamp < cutoff) continue;
        if (upcoming.empty() && timestamp >= currentMinute) upcoming = item.title;
        if (timestamp > threshold) break;
        if (!automatic || timestamp < currentMinute || timestamp < when(L"%Y-%m-%d %H:%M", armed) ||
            !trustedMeeting(item.value))
            continue;
        auto key = timestamp + item.value;
        if (joined.insert(key).second) {
            if (desktopTest)
                pendingQuery = item.value;
            else if (!testing)
                launch(item.value);
            break;
        }
    }
    if (upcoming != nextMeeting) {
        nextMeeting = upcoming;
        updateTrayTip();
    }
}
void AppCore::addMeetings(Items& list, bool empty) {
    auto now = time(nullptr);
    auto start = when(L"%Y-%m-%d %H:%M", now - 60);
    auto end = when(L"%Y-%m-%d %H:%M", now + std::clamp(integer(db.get(L"joinLead"), 1), 0, 10) * 60);
    auto term = lower(trim(query));
    for (auto& event : meetings) {
        if (event.title < start) continue;
        if (empty && event.title.substr(0, 16) > end) break;
        if (!empty && (term.size() < 3 || event.match(term) < 0)) continue;
        list.push_back(event);
        if (empty || list.size() >= 5) break;
    }
}
void AppCore::meetingDetails(Item item) {
    dialog(item.title, item.value, [this, item](Str) {
        if (lower(item.value).rfind(L"https://", 0) == 0) perform(item);
    });
}
}
