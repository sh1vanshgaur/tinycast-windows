#include "platform.h"
#include <sstream>

namespace tc {
namespace {
std::optional<DYNAMIC_TIME_ZONE_INFORMATION> zone(Str name) {
    static const Values cities{{L"utc", L"UTC"},
                               {L"gmt", L"UTC"},
                               {L"z", L"UTC"},
                               {L"london", L"GMT Standard Time"},
                               {L"dublin", L"GMT Standard Time"},
                               {L"paris", L"Romance Standard Time"},
                               {L"madrid", L"Romance Standard Time"},
                               {L"berlin", L"W. Europe Standard Time"},
                               {L"amsterdam", L"W. Europe Standard Time"},
                               {L"rome", L"W. Europe Standard Time"},
                               {L"zurich", L"W. Europe Standard Time"},
                               {L"cairo", L"Egypt Standard Time"},
                               {L"moscow", L"Russian Standard Time"},
                               {L"new york", L"Eastern Standard Time"},
                               {L"nyc", L"Eastern Standard Time"},
                               {L"et", L"Eastern Standard Time"},
                               {L"toronto", L"Eastern Standard Time"},
                               {L"chicago", L"Central Standard Time"},
                               {L"ct", L"Central Standard Time"},
                               {L"denver", L"Mountain Standard Time"},
                               {L"mt", L"Mountain Standard Time"},
                               {L"los angeles", L"Pacific Standard Time"},
                               {L"seattle", L"Pacific Standard Time"},
                               {L"san francisco", L"Pacific Standard Time"},
                               {L"pt", L"Pacific Standard Time"},
                               {L"vancouver", L"Pacific Standard Time"},
                               {L"phoenix", L"US Mountain Standard Time"},
                               {L"mexico city", L"Central Standard Time (Mexico)"},
                               {L"sao paulo", L"E. South America Standard Time"},
                               {L"tokyo", L"Tokyo Standard Time"},
                               {L"jst", L"Tokyo Standard Time"},
                               {L"beijing", L"China Standard Time"},
                               {L"shanghai", L"China Standard Time"},
                               {L"hong kong", L"China Standard Time"},
                               {L"singapore", L"Singapore Standard Time"},
                               {L"delhi", L"India Standard Time"},
                               {L"mumbai", L"India Standard Time"},
                               {L"kolkata", L"India Standard Time"},
                               {L"india", L"India Standard Time"},
                               {L"ist", L"India Standard Time"},
                               {L"dubai", L"Arabian Standard Time"},
                               {L"seoul", L"Korea Standard Time"},
                               {L"sydney", L"AUS Eastern Standard Time"},
                               {L"melbourne", L"AUS Eastern Standard Time"},
                               {L"auckland", L"New Zealand Standard Time"},
                               {L"bangkok", L"SE Asia Standard Time"}};
    DYNAMIC_TIME_ZONE_INFORMATION info{};
    name = lower(trim(name));
    if (name == L"local") {
        if (GetDynamicTimeZoneInformation(&info) == TIME_ZONE_ID_INVALID) return {};
        return info;
    }
    auto slash = name.rfind(L'/');
    if (slash != Str::npos) name = replace(name.substr(slash + 1), L"_", L" ");
    if (auto i = cities.find(name); i != cities.end())
        name = lower(i->second);
    else if (name.find(L"standard time") == Str::npos)
        return {};
    for (DWORD i = 0; EnumDynamicTimeZoneInformation(i, &info) == ERROR_SUCCESS; ++i)
        if (name == lower(info.TimeZoneKeyName)) return info;
    return {};
}
bool toUtc(const DYNAMIC_TIME_ZONE_INFORMATION& z, const SYSTEMTIME& clock, SYSTEMTIME& utc) {
    SYSTEMTIME verify{};
    return TzSpecificLocalTimeToSystemTimeEx(&z, &clock, &utc) &&
           SystemTimeToTzSpecificLocalTimeEx(&z, &utc, &verify) && verify.wHour == clock.wHour &&
           verify.wMinute == clock.wMinute && verify.wDay == clock.wDay;
}
}
time_t inZone(const Str& name, tm date) {
    auto z = zone(name);
    if (!z || _mkgmtime(&date) < 0) return -1;
    SYSTEMTIME src{}, utc{};
    src.wYear = WORD(date.tm_year + 1900);
    src.wMonth = WORD(date.tm_mon + 1);
    src.wDay = WORD(date.tm_mday);
    src.wHour = WORD(date.tm_hour);
    src.wMinute = WORD(date.tm_min);
    src.wSecond = WORD(date.tm_sec);
    if (!toUtc(*z, src, utc)) return -1;
    date.tm_year = utc.wYear - 1900;
    date.tm_mon = utc.wMonth - 1;
    date.tm_mday = utc.wDay;
    date.tm_hour = utc.wHour;
    date.tm_min = utc.wMinute;
    date.tm_sec = utc.wSecond;
    return _mkgmtime(&date);
}
std::optional<Result> clockResult(Str q) {
    if (q.size() > 96 || q.size() < 4) return {};
    SYSTEMTIME utc{}, out{};
    GetSystemTime(&utc);
    Str dest;
    if (q.rfind(L"time in ", 0) == 0 || q.rfind(L"now in ", 0) == 0)
        dest = trim(q.substr(q.find(L"in ") + 3));
    else {
        auto p = q.find(L" to ");
        if (p == Str::npos) p = q.find(L" in ");
        if (p == Str::npos || !iswdigit(q.front())) return {};
        dest = trim(q.substr(p + 4));
        auto space = q.find(L' ');
        if (space >= p) return {};
        auto timePart = q.substr(0, space);
        auto src = trim(q.substr(space, p - space));
        if (src.rfind(L"am ", 0) == 0 || src.rfind(L"pm ", 0) == 0) {
            timePart += src.substr(0, 2);
            src = trim(src.substr(3));
        }
        auto z = zone(src);
        if (!z) return {};
        bool pm = timePart.size() >= 2 && timePart.substr(timePart.size() - 2) == L"pm";
        bool am = timePart.size() >= 2 && timePart.substr(timePart.size() - 2) == L"am";
        if (am || pm) timePart.resize(timePart.size() - 2);
        auto parts = split(timePart, L':');
        int hour = integer(parts.front(), -1), minute = parts.size() == 2 ? integer(parts.back(), -1) : 0;
        if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || parts.size() > 2 ||
            ((am || pm) && (!hour || hour > 12)))
            return {};
        if (am || pm) hour = hour % 12 + (pm ? 12 : 0);
        SYSTEMTIME at{};
        if (!SystemTimeToTzSpecificLocalTimeEx(&*z, &utc, &at)) return {};
        at.wHour = WORD(hour);
        at.wMinute = WORD(minute);
        if (!toUtc(*z, at, utc)) return {};
    }
    auto destination = zone(dest);
    if (!destination || !SystemTimeToTzSpecificLocalTimeEx(&*destination, &utc, &out)) return {};
    wchar_t buf[64]{};
    swprintf_s(buf, L"%02u:%02u", out.wHour, out.wMinute);
    return Result{buf, dest + L" · " + to_wstring(out.wYear) + L"-" + to_wstring(out.wMonth) + L"-" +
                           to_wstring(out.wDay)};
}
}
