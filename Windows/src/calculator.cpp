#include "model.h"
#include <sstream>
#include <iomanip>

namespace tc {
namespace {
constexpr double pi = 3.14159265358979323846;

struct Parser {
    const wchar_t* p;
    bool operation = false;

    void spaces() {
        while (iswspace(*p)) ++p;
    }
    bool take(View op) {
        spaces();
        if (wcsncmp(p, op.data(), op.size())) return false;
        p += op.size();
        operation = true;
        return true;
    }
    double expression(int minPrec = 0, int depth = 0) {
        if (depth > 40) throw 0;
        double n;
        spaces();
        if (take(L"(")) {
            n = expression(0, depth + 1);
            if (!take(L")")) throw 0;
        } else if (take(L"-"))
            n = -expression(3, depth + 1);
        else if (take(L"+"))
            n = expression(3, depth + 1);
        else if (take(L"pi") || take(L"π"))
            n = pi;
        else if (iswalpha(*p)) {
            auto start = p;
            while (iswalpha(*p)) ++p;
            Str f(start, p);
            if (f == L"e")
                n = exp(1.);
            else {
                if (!take(L"(")) throw 0;
                double a = expression(0, depth + 1);
                if (!take(L")")) throw 0;
                if (f == L"cbrt")
                    n = cbrt(a);
                else if (f == L"asin")
                    n = asin(a);
                else if (f == L"acos")
                    n = acos(a);
                else if (f == L"atan")
                    n = atan(a);
                else if (f == L"sinh")
                    n = sinh(a);
                else if (f == L"cosh")
                    n = cosh(a);
                else if (f == L"tanh")
                    n = tanh(a);
                else if (f == L"degrees")
                    n = a * 180 / pi;
                else if (f == L"radians")
                    n = a * pi / 180;
                else if (f == L"sqrt")
                    n = sqrt(a);
                else if (f == L"sin")
                    n = sin(a);
                else if (f == L"cos")
                    n = cos(a);
                else if (f == L"tan")
                    n = tan(a);
                else if (f == L"log")
                    n = log10(a);
                else if (f == L"ln")
                    n = log(a);
                else if (f == L"abs")
                    n = fabs(a);
                else if (f == L"floor")
                    n = floor(a);
                else if (f == L"ceil")
                    n = ceil(a);
                else if (f == L"round")
                    n = round(a);
                else if (f == L"exp")
                    n = exp(a);
                else
                    throw 0;
            }
        } else {
            wchar_t* end;
            n = wcstod(p, &end);
            if (end == p) throw 0;
            p = end;
        }
        for (;;) {
            spaces();
            if (take(L"%")) {
                n /= 100;
                continue;
            }
            if (take(L"!")) {
                if (n < 0 || n > 170 || n != floor(n)) throw 0;
                n = tgamma(n + 1);
                continue;
            }
            wchar_t op = *p;
            int prec = op == L'+' || op == L'-'                               ? 1
                       : op == L'*' || op == L'/' || op == L'×' || op == L'÷' ? 2
                       : op == L'^'                                           ? 3
                                                                              : 0;
            if (!prec || prec < minPrec) return n;
            ++p;
            operation = true;
            auto start = p;
            double v = expression(prec + (prec == 3 ? 0 : 1), depth + 1);
            auto end = p;
            while (end > start && iswspace(end[-1])) --end;
            if (prec == 1 && end > start && end[-1] == L'%') v *= n;
            switch (op) {
            case L'+':
                n += v;
                break;
            case L'-':
                n -= v;
                break;
            case L'^':
                n = pow(n, v);
                break;
            case L'/':
            case L'÷':
                n /= v;
                break;
            default:
                n *= v;
                break;
            }
        }
    }
};

struct Unit {
    const wchar_t* names;
    int dimension;
    double scale;
    double shift = 0;
};
const Unit units[] = {{L"m meter metre", 0, 1},
                      {L"cm centimeter", 0, .01},
                      {L"mm millimeter", 0, .001},
                      {L"km kilometer", 0, 1000},
                      {L"ft feet foot", 0, .3048},
                      {L"in inch inches", 0, .0254},
                      {L"yd yard", 0, .9144},
                      {L"mi mile", 0, 1609.344},
                      {L"nmi", 0, 1852},
                      {L"kg kilogram", 1, 1},
                      {L"g gram", 1, .001},
                      {L"mg milligram", 1, .000001},
                      {L"lb pound", 1, .45359237},
                      {L"oz ounce", 1, .028349523125},
                      {L"tonne", 1, 1000},
                      {L"s sec second", 2, 1},
                      {L"ms millisecond", 2, .001},
                      {L"min minute", 2, 60},
                      {L"h hr hour", 2, 3600},
                      {L"d day", 2, 86400},
                      {L"week", 2, 604800},
                      {L"workday", 2, 28800},
                      {L"c °c celsius", 3, 1},
                      {L"f °f fahrenheit", 3, 5. / 9., -32 * 5. / 9.},
                      {L"k kelvin", 3, 1, -273.15},
                      {L"b byte", 4, 1},
                      {L"kb", 4, 1e3},
                      {L"mb", 4, 1e6},
                      {L"gb", 4, 1e9},
                      {L"tb", 4, 1e12},
                      {L"kib", 4, 1024},
                      {L"mib", 4, 1048576},
                      {L"gib", 4, 1073741824},
                      {L"bit", 4, .125},
                      {L"l liter litre", 5, 1},
                      {L"ml milliliter", 5, .001},
                      {L"gal gallon", 5, 3.785411784},
                      {L"cup", 5, .2365882365},
                      {L"tsp teaspoon", 5, .0049289216},
                      {L"tbsp tablespoon", 5, .0147867648},
                      {L"mph", 6, .44704},
                      {L"km/h kph kmph", 6, 1 / 3.6},
                      {L"m/s", 6, 1},
                      {L"rad radian", 7, 1},
                      {L"deg degree °", 7, pi / 180},
                      {L"m² sqm", 8, 1},
                      {L"ft² sqft", 8, .09290304},
                      {L"acre", 8, 4046.8564224},
                      {L"ha", 8, 10000},
                      {L"j joule", 9, 1},
                      {L"kj", 9, 1000},
                      {L"kcal", 9, 4184},
                      {L"kwh", 9, 3600000},
                      {L"wh", 9, 3600},
                      {L"cal", 9, 4.184},
                      {L"μm um micron", 0, 1e-6},
                      {L"nm", 0, 1e-9},
                      {L"mil", 0, .0000254},
                      {L"stone st", 1, 6.35029318},
                      {L"mcg", 1, .000000001},
                      {L"μs us", 2, .000001},
                      {L"ns", 2, 1e-9},
                      {L"fortnight", 2, 1209600},
                      {L"pb", 4, 1e15},
                      {L"tib", 4, 1099511627776.},
                      {L"kbit", 4, 125},
                      {L"mbit", 4, 125000},
                      {L"gbit", 4, 125000000},
                      {L"m3 m³", 5, 1000},
                      {L"cm³ cm3 cc", 5, .001},
                      {L"ft3 ft³", 5, 28.316846592},
                      {L"pt pint", 5, .473176473},
                      {L"qt quart", 5, .946352946},
                      {L"floz", 5, .0295735295625},
                      {L"knot kn kt", 6, 1852. / 3600.},
                      {L"fps ft/s", 6, .3048},
                      {L"km2 km²", 8, 1000000},
                      {L"ft2", 8, .09290304},
                      {L"cm2 cm²", 8, .0001},
                      {L"m2", 8, 1},
                      {L"in2 in²", 8, .00064516},
                      {L"mi2 mi²", 8, 2589988.110336},
                      {L"pa pascal", 11, 1},
                      {L"kpa", 11, 1000},
                      {L"bar", 11, 100000},
                      {L"psi", 11, 6894.757293},
                      {L"atm atmosphere", 11, 101325},
                      {L"mmhg torr", 11, 101325. / 760},
                      {L"w watt", 12, 1},
                      {L"kw", 12, 1000},
                      {L"mw", 12, 1e6},
                      {L"hp horsepower", 12, 745.699872},
                      {L"px pixel", 13, 1},
                      {L"em rem", 13, 16},
                      {L"hz hertz", 14, 1},
                      {L"khz", 14, 1000},
                      {L"mhz", 14, 1e6},
                      {L"ghz", 14, 1e9},
                      {L"bps", 15, 1},
                      {L"kbps", 15, 1000},
                      {L"mbps", 15, 1e6},
                      {L"gbps", 15, 1e9},
                      {L"mb/s", 15, 8e6},
                      {L"gb/s", 15, 8e9}};

std::optional<Unit> unit(Str s, const Rates& rates) {
    if (auto i = rates.find(s); i != rates.end() && i->second > 0) return Unit{L"", 10, 1 / i->second};
    for (auto& u : units) {
        View names(u.names);
        while (!names.empty()) {
            auto pos = names.find(L' ');
            auto word = names.substr(0, pos);
            if (word == s || (s.size() > 2 && s.back() == 's' && word == View(s).substr(0, s.size() - 1)))
                return u;
            if (pos == View::npos) break;
            names.remove_prefix(pos + 1);
        }
    }
    return {};
}

Str number(double value) {
    if (!std::isfinite(value)) throw 0;
    std::wostringstream s;
    s << std::setprecision(12) << (std::abs(value) < 1e-15 ? 0. : value);
    return s.str();
}

std::optional<Result> quantities(const Str& q, const Rates& rates) {
    if (q.empty() || (!iswdigit(q.front()) && q.front() != L'-')) return {};
    auto end = q.find(L" to ");
    if (end == Str::npos) end = q.rfind(L" in ");
    auto input = q.substr(0, end);
    auto target = end == Str::npos ? Str() : trim(q.substr(end + 4));
    const wchar_t* p = input.c_str();
    double total = 0;
    int dimension = -1, terms = 0;
    Str first;
    while (*p) {
        while (iswspace(*p)) ++p;
        if (!*p) break;
        int sign = *p == L'-' ? -1 : 1;
        if (*p == L'-' || *p == L'+') ++p;
        wchar_t* after = nullptr;
        double n = wcstod(p, &after);
        if (after == p) return {};
        p = after;
        while (iswspace(*p)) ++p;
        auto start = p;
        while (iswalpha(*p) || *p == L'°' || *p == L'²' || *p == L'³' || *p == L'/') ++p;
        if (start == p) return {};
        Str label(start, p);
        auto u = unit(label, rates);
        if (!u || u->dimension == 3 || (terms && dimension != u->dimension)) return {};
        if (!terms) first = label;
        dimension = u->dimension;
        total += sign * n * u->scale;
        ++terms;
    }
    if (terms < 2 || (end != Str::npos && target.empty())) return {};
    if (target.empty()) target = first;
    auto out = unit(target, rates);
    if (!out || out->dimension != dimension) return {};
    return Result{number(total / out->scale), target};
}
std::optional<Result> statistics(const Str& q) {
    auto pos = q.find(L' ');
    auto op = q.substr(0, pos);
    if (pos == Str::npos || (op != L"average" && op != L"mean" && op != L"min" && op != L"max" &&
                             op != L"sum" && op != L"median"))
        return {};
    auto list = split(replace(q.substr(pos + 1), L"of ", L""), L',');
    if (list.size() < 2) return {};
    std::vector<double> values;
    double total = 0;
    for (auto& entry : list) {
        auto s = trim(entry);
        if (s.empty()) return {};
        Parser p{s.c_str()};
        double value = p.expression();
        if (*p.p || !std::isfinite(value)) return {};
        values.push_back(value);
        total += value;
    }
    std::sort(values.begin(), values.end());
    auto count = values.size();
    double result = op == L"sum"      ? total
                    : op == L"min"    ? values.front()
                    : op == L"max"    ? values.back()
                    : op == L"median" ? (values[(count - 1) / 2] + values[count / 2]) / 2
                                      : total / double(count);
    return Result{number(result), op};
}

std::optional<Result> dateResult(Str q, std::time_t now) {
    std::tm t{};
    if (localtime_s(&t, &now)) return {};
    if (q.rfind(L"days until ", 0) == 0 || q.rfind(L"days since ", 0) == 0) {
        auto date = trim(q.substr(11));
        if (date.size() != 10 || date[4] != L'-' || date[7] != L'-' ||
            date.find_first_not_of(L"0123456789-") != Str::npos) return {};
        auto year = integer(date.substr(0, 4)), month = integer(date.substr(5, 2)), day = integer(date.substr(8));
        if (year < 1970 || year > 3000 || month < 1 || month > 12 || day < 1 || day > 31) return {};
        std::tm target{};
        target.tm_year = year - 1900;
        target.tm_mon = month - 1;
        target.tm_mday = day;
        t.tm_hour = t.tm_min = t.tm_sec = 0;
        // Compare calendar days independently of daylight saving changes.
        auto then = _mkgmtime(&target), today = _mkgmtime(&t);
        if (then == -1 || today == -1 || target.tm_mday != day) return {};
        auto span = (then - today) / 86400;
        return Result{std::to_wstring(q[5] == L's' ? -span : span), L"Days"};
    }
    if (q.rfind(L"in ", 0) == 0) q = L"today + " + trim(q.substr(3));
    bool clock = q == L"now" || q == L"time";
    if (q == L"tomorrow")
        ++t.tm_mday;
    else if (q == L"yesterday")
        --t.tm_mday;
    else if (!clock && q != L"today" && q != L"date") {
        std::wistringstream args(replace(replace(q, L"today + ", L""), L"today - ", L"-"));
        Str unitName, suffix, extra;
        int count;
        if (!(args >> count >> unitName) || count < -10000 || count > 10000) return {};
        if (args >> suffix) {
            if (suffix == L"ago")
                count *= -1;
            else if (suffix != L"later")
                return {};
            if (args >> extra) return {};
        } else if (q.find(L"today ") != 0)
            return {};
        if (unitName == L"days" || unitName == L"day")
            t.tm_mday += count;
        else if (unitName == L"weeks" || unitName == L"week")
            t.tm_mday += count * 7;
        else if (unitName == L"months" || unitName == L"month")
            t.tm_mon += count;
        else if (unitName == L"years" || unitName == L"year")
            t.tm_year += count;
        else
            return {};
    }
    t.tm_isdst = -1;
    if (mktime(&t) == -1) return {};
    wchar_t result[128]{};
    wcsftime(result, 128, clock ? L"%H:%M:%S" : L"%A, %d %B %Y", &t);
    return Result{result, clock ? L"Local time" : L"Date"};
}
}

std::optional<Result> evaluate(Str input, const Rates& rates, std::time_t now, const Str& home) {
    Str q = lower(trim(input));
    if (q.empty() || q.size() > 400) return {};
    bool forced = q.front() == L'=';
    if (forced) q.erase(0, 1);
    if (q.empty()) return {};
    if (iswalpha(q[0]) || q.find(L" ago") != Str::npos || q.find(L" later") != Str::npos)
        if (auto date = dateResult(q, now)) return date;
    try {
        if (auto cash = money(q, rates, home)) return cash;
        if (auto stats = statistics(q)) return stats;
        q = replace(replace(q, L"−", L"-"), L" x ", L"*");
        if (auto mixed = quantities(q, rates)) return mixed;
        q = replace(replace(q, L" per cent", L"%"), L" percent", L"%");
        q = replace(replace(replace(q, L" plus ", L"+"), L" minus ", L"-"), L" times ", L"*");
        q = replace(replace(replace(q, L" divided by ", L"/"), L" squared", L"^2"), L" cubed", L"^3");
        q = replace(replace(q, L"half of ", L"0.5*"), L" of ", L"*");
        if (auto off = q.find(L"% off "); off != Str::npos)
            q = L"(1-(" + q.substr(0, off) + L")%)*(" + q.substr(off + 6) + L")";
        if (q.rfind(L"log ", 0) == 0) {
            auto base = q.find(L" base ");
            if (base != Str::npos) q = L"ln(" + q.substr(4, base - 4) + L")/ln(" + q.substr(base + 6) + L")";
        }
        Parser p{q.c_str()};
        double value = p.expression();
        Str tail = trim(p.p);
        if (tail.empty()) {
            if (!forced && !p.operation) return {};
            return Result{number(value), L"Result"};
        }
        size_t pos = tail.find(L" to ");
        if (pos == Str::npos) pos = tail.rfind(L" in ");
        if (pos == Str::npos) {
            if (p.operation && unit(tail, rates)) return Result{number(value), tail};
            return {};
        }
        Str source = trim(tail.substr(0, pos)), dest = trim(tail.substr(pos + 4));
        auto a = unit(source, rates), b = unit(dest, rates);
        if (!a || !b || a->dimension != b->dimension) return {};
        if (b->dimension == 10)
            for (auto& c : dest) c = static_cast<wchar_t>(towupper(c));
        return Result{number((value * a->scale + a->shift - b->shift) / b->scale), dest};
    } catch (int) {
        return {};
    }
}

std::optional<unsigned> color(Str q) {
    if (q.size() > 5 && q.rfind(L"rgb(", 0) == 0 && q.back() == L')') {
        auto parts = split(q.substr(4, q.size() - 5), L',');
        if (parts.size() != 3) return {};
        unsigned value = 0;
        for (auto& part : parts) {
            auto channel = integer(trim(part), -1);
            if (channel < 0 || channel > 255) return {};
            value = (value << 8) | unsigned(channel);
        }
        return value;
    }
    bool hash = !q.empty() && q[0] == L'#';
    if (hash) q.erase(0, 1);
    if (q.size() == 3 && hash) q = Str{q[0], q[0], q[1], q[1], q[2], q[2]};
    if (q.size() != 6 || !std::all_of(q.begin(), q.end(), [](wchar_t c) { return iswxdigit(c); })) return {};
    if (!hash && q.find_first_of(L"0123456789") == Str::npos) return {};
    return wcstoul(q.c_str(), nullptr, 16);
}
Str colorText(unsigned rgb) {
    return L"rgb(" + std::to_wstring(rgb >> 16) + L", " + std::to_wstring((rgb >> 8) & 255) + L", " +
           std::to_wstring(rgb & 255) + L")";
}
}
