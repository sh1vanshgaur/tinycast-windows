#include "core.h"
#include <chrono>

namespace tc {
namespace {
long long nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}
int unit(View word) {
    if (word == L"s" || word == L"sec" || word == L"seconds" || word == L"second") return 1;
    if (word == L"m" || word == L"min" || word == L"minutes" || word == L"minute") return 60;
    if (word == L"h" || word == L"hr" || word == L"hours" || word == L"hour") return 3600;
    if (word == L"d" || word == L"days" || word == L"day") return 86400;
    return 0;
}
}

std::optional<Countdown> countdown(View text) {
    if (text.size() < 7 || text.size() > 300) return {};
    auto q = lower(Str(text));
    size_t i = 0;
    Str label;
    if (q.rfind(L"timer ", 0) == 0)
        i = 6;
    else if (q.rfind(L"remind me in ", 0) == 0)
        i = 13;
    else if (q.rfind(L"remind me to ", 0) == 0) {
        auto at = q.rfind(L" in ");
        if (at == Str::npos || at <= 13) return {};
        label = trim(text.substr(13, at - 13));
        i = at + 4;
    } else
        return {};
    auto skip = [&] {
        while (i < q.size() && q[i] == L' ') ++i;
    };
    int seconds = 0;
    skip();
    while (i < q.size() && q[i] >= L'0' && q[i] <= L'9') {
        int value = 0;
        do {
            value = value * 10 + int(q[i++] - L'0');
            if (value > 2592000) return {};
        } while (i < q.size() && q[i] >= L'0' && q[i] <= L'9');
        skip();
        auto start = i;
        while (i < q.size() && iswalpha(q[i])) ++i;
        int factor = unit(View(q).substr(start, i - start));
        if (!factor || value > (2592000 - seconds) / factor) return {};
        seconds += factor * value;
        skip();
    }
    if (!seconds) return {};
    if (i < q.size()) {
        if (!label.empty() || (i && q[i - 1] != L' ')) return {};
        if (q.compare(i, 3, L"to ") == 0) i += 3;
        label = trim(text.substr(i));
    }
    if (label.size() > 200) return {};
    return Countdown{seconds, label};
}

Str alarmRemaining(const Str& deadline) {
    auto seconds = std::max(0LL, (_wtoi64(deadline.c_str()) - nowMs() + 999) / 1000);
    wchar_t clock[36]{};
    swprintf_s(clock, L"%02lld:%02lld:%02lld", seconds / 3600, seconds / 60 % 60, seconds % 60);
    return clock;
}

void AppCore::startCountdown(const Countdown& alarm) {
    if (integer(db.scalar("SELECT count(*) FROM alarms")) >= 64) {
        report(tr(L"Too many active timers"));
        return;
    }
    auto due = nowMs() + 1000LL * alarm.seconds;
    auto label = alarm.label.empty() ? tr(L"Timer") : alarm.label;
    if (!db.exec("INSERT INTO alarms VALUES(?,?,?)", {guid(), to_wstring(due), label})) {
        report(tr(L"Could not save timer"));
        return;
    }
    refreshAlarms();
    navigate(Screen::Timers);
    notice = tr(L"Timer started") + L"   ·   " + when(L"%H:%M:%S", time_t(due / 1000));
    SetTimer(hwnd, timerReport, 2200, nullptr);
    draw();
}

void AppCore::cancelAlarm(const Item& item) {
    confirm(tr(L"Cancel timer?") + L"  " + item.title, [this, id = item.id] {
        db.exec("DELETE FROM alarms WHERE id=?", {id});
        refreshAlarms();
    });
}

void AppCore::refreshAlarms() {
    KillTimer(hwnd, timerAlarm);
    auto now = nowMs();
    Str expired;
    for (const auto& record :
         db.query("SELECT id,label FROM alarms WHERE due<=? ORDER BY due", {to_wstring(now)})) {
        if (db.exec("DELETE FROM alarms WHERE id=?", {record[0]}))
            expired += (expired.empty() ? L"" : L"  ·  ") + record[1];
    }
    auto due = _wtoi64(db.scalar("SELECT min(due) FROM alarms").c_str());
    if (due) SetTimer(hwnd, timerAlarm, UINT(std::clamp(due - now, 10LL, 2147483647LL)), nullptr);
    if (visible && screen == Screen::Timers) {
        loadSource();
        filter();
        draw();
    }
    if (!expired.empty()) {
        if (!testing && !desktopTest) MessageBeep(MB_ICONINFORMATION);
        report(tr(L"Time’s up") + L"   ·   " + expired);
    }
}
}
