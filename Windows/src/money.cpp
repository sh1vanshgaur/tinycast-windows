#include "model.h"
#include <iomanip>
#include <sstream>
#define UCHAR_TYPE wchar_t
#include <icu.h>

namespace tc {
namespace {
Str code(Str name, const Rates& rates) {
    static const Values names{{L"$", L"usd"}, {L"us$", L"usd"}, {L"dollar", L"usd"},
                              {L"dollars", L"usd"}, {L"us dollars", L"usd"}, {L"₹", L"inr"},
                              {L"rs", L"inr"}, {L"rs.", L"inr"}, {L"rupee", L"inr"},
                              {L"rupees", L"inr"}, {L"indian rupees", L"inr"}, {L"€", L"eur"},
                              {L"euro", L"eur"}, {L"euros", L"eur"}, {L"£", L"gbp"},
                              {L"pound", L"gbp"}, {L"pounds", L"gbp"}, {L"yen", L"jpy"},
                              {L"¥", L"jpy"}, {L"yuan", L"cny"}, {L"₩", L"krw"},
                              {L"a$", L"aud"}, {L"c$", L"cad"}, {L"ca$", L"cad"}};
    if (auto it = names.find(name); it != names.end()) return it->second;
    if (name.size() != 3) return {};
    // Recognize explicit pairs before the first download using the project's fiat catalog.
    constexpr View codes =
        L" aed afn all amd aoa ars aud awg azn bam bbd bdt bhd bif bmd bnd bob brl bsd btn bwp byn bzd "
        L"cad cdf chf clf clp cnh cny cop crc cup cve czk djf dkk dop dzd egp ern etb eur fjd fkp gbp gel "
        L"ggp ghs gip gmd gnf gtq gyd hkd hnl htg huf idr ils imp inr iqd irr isk jep jmd jod jpy kes kgs "
        L"khr kmf kpw krw kwd kyd kzt lak lbp lkr lrd lsl lyd mad mdl mga mkd mmk mnt mop mru mur mvr mwk "
        L"mxn myr mzn nad ngn nio nok npr nzd omr pab pen pgk php pkr pln pyg qar ron rsd rub rwf sar sbd "
        L"scr sdg sek sgd shp sle sos srd stn syp szl thb tjs tmt tnd top try ttd twd tzs uah ugx usd uyu "
        L"uzs ves vnd vuv wst xaf xag xau xcd xcg xdr xof xpf yer zar zmw ";
    return rates.count(name) || codes.find(L" " + name + L" ") != View::npos ? name : Str{};
}
Str upper(Str s) {
    for (auto& c : s) c = wchar_t(towupper(c));
    return s;
}
std::optional<double> decimal(Str s) {
    if (s.empty() || s.size() > 32) return {};
    bool minus = s.front() == L'-';
    if (minus || s.front() == L'+') s.erase(0, 1);
    if (s.empty() || s == L"." || s.find_first_not_of(L"0123456789,.") != Str::npos) return {};
    if (s.find(L',') != Str::npos) {
        auto dot = s.find(L'.');
        if (dot != Str::npos && s.find(L',', dot) != Str::npos) return {};
        auto parts = split(s.substr(0, dot), L',');
        if (parts.back().size() != 3 || parts.front().empty() || parts.front().size() > 3) return {};
        size_t group = parts.size() > 2 ? parts[1].size() : 3;
        if ((group != 2 && group != 3) || parts.front().size() > group) return {};
        for (size_t i = 1; i + 1 < parts.size(); ++i)
            if (parts[i].size() != group) return {};
        s = replace(s, L",", L"");
    }
    wchar_t* end = nullptr;
    double value = wcstod(s.c_str(), &end);
    if (*end || !std::isfinite(value)) return {};
    return minus ? -value : value;
}
struct Amount {
    double value;
    Str currency, digits;
};
std::optional<Amount> amount(const Str& input, const Rates& rates) {
    auto first = input.find_first_of(L"0123456789+-.");
    if (first == Str::npos) {
        auto source = code(input, rates);
        if (source.empty()) return {};
        return Amount{1, source, {}};
    }
    if (first == 2 && input.substr(0, 3) == L"rs.") first = input.find_first_of(L"0123456789+-.", 3);
    if (first == Str::npos) return {};
    auto end = input.find_first_not_of(L"0123456789.,", first + 1);
    auto digits = input.substr(first, end - first);
    auto value = decimal(digits);
    if (!value || (first && end != Str::npos)) return {};
    Str label = first ? trim(input.substr(0, first)) : end == Str::npos ? L"" : trim(input.substr(end));
    auto source = code(label, rates);
    if (!label.empty() && source.empty()) return {};
    return Amount{*value, source, std::move(digits)};
}
Str display(double value) {
    std::wostringstream out;
    if (std::abs(value) >= 1.e12 || (value && std::abs(value) < .0001))
        out << std::setprecision(8) << value;
    else {
        out << std::fixed << std::setprecision(std::abs(value) < 1 ? 6 : 2) << value;
        auto result = out.str();
        while (result.back() == L'0') result.pop_back();
        if (result.back() == L'.') result.pop_back();
        return result;
    }
    return out.str();
}
}
CurrencyLabel currencyLabel(Str number, const Str& iso, const std::string& language) {
    auto label = [&](UCurrNameStyle style) {
        UErrorCode error = U_ZERO_ERROR;
        int32_t length = 0;
        auto text = ucurr_getName(iso.c_str(), language.c_str(), style, nullptr, &length, &error);
        return U_SUCCESS(error) && text && length > 0 ? Str(text, length) : iso;
    };
    auto symbol = label(UCURR_SYMBOL_NAME);
    if (symbol == iso) symbol = label(UCURR_NARROW_SYMBOL_NAME);
    bool negative = !number.empty() && number.front() == L'-';
    if (negative || (!number.empty() && number.front() == L'+')) number.erase(0, 1);
    if (number.find_first_of(L"eE") == Str::npos) {
        number = replace(number, L",", L"");
        auto dot = number.find(L'.');
        Str whole = number.substr(0, dot);
        Str fraction = dot == Str::npos ? Str{} : number.substr(dot + 1);
        whole.erase(0, whole.find_first_not_of(L'0'));
        if (whole.empty()) whole = L"0";
        size_t width = 3;
        for (size_t pos = whole.size(); pos > width;) {
            pos -= width;
            whole.insert(pos, 1, L',');
            if (iso == L"INR") width = 2;
        }
        // Pad minor units without rounding away precision on small conversions.
        UErrorCode error = U_ZERO_ERROR;
        int places = ucurr_getDefaultFractionDigits(iso.c_str(), &error);
        if (U_SUCCESS(error) && places > 0 && fraction.size() < size_t(places))
            fraction.resize(size_t(places), L'0');
        number = fraction.empty() ? whole : whole + L"." + fraction;
    }
    return {(negative ? L"−" : L"") + symbol + L" " + number, label(UCURR_LONG_NAME)};
}

std::optional<Result> money(const Str& query, const Rates& rates, const Str& home) {
    if (query.size() < 2 || query.size() > 128) return {};
    bool digits = query.find_first_of(L"0123456789") != Str::npos;
    if (!digits && query.find(L' ') == Str::npos) return {};
    Str q = query.rfind(L"convert ", 0) == 0 ? trim(query.substr(8)) : query;
    auto splitAt = q.rfind(L" split ");
    auto tipAt = q.find(L"% tip on ");
    if (splitAt != Str::npos || tipAt != Str::npos) {
        int people = 1;
        if (splitAt != Str::npos) {
            people = integer(trim(q.substr(splitAt + 7)));
            if (people < 1 || people > 10000) return {};
            q = trim(q.substr(0, splitAt));
        }
        double tip = 0;
        if (tipAt != Str::npos) {
            if (tipAt + 9 >= q.size()) return {};
            auto percent = decimal(trim(q.substr(0, tipAt)));
            if (!percent || *percent < 0 || *percent > 1000) return {};
            tip = *percent / 100;
            q = trim(q.substr(tipAt + 9));
        }
        auto bill = amount(q, rates);
        if (!bill || bill->digits.empty() || bill->value < 0) return {};
        Str unit = bill->currency.empty() ? L"" : upper(bill->currency) + L" · ";
        if (splitAt != Str::npos)
            return Result{display(bill->value * (1 + tip) / people), unit + L"Per person"};
        return Result{display(bill->value * tip), unit + L"Tip · Total " + display(bill->value * (1 + tip))};
    }

    auto sep = q.rfind(L" to ");
    if (sep == Str::npos) sep = q.rfind(L" in ");
    Str target;
    if (sep != Str::npos) {
        target = code(trim(q.substr(sep + 4)), rates);
        if (target.empty()) return {};
        q = trim(q.substr(0, sep));
    } else if (auto gap = q.rfind(L' '); gap != Str::npos) {
        auto left = trim(q.substr(0, gap));
        auto source = amount(left, rates);
        if (source && !source->currency.empty()) {
            target = code(q.substr(gap + 1), rates);
            if (!target.empty()) q = left;
        }
    }
    auto source = amount(q, rates);
    if (!source || source->currency.empty()) return {};
    if (target.empty()) {
        if (source->digits.empty() || home.empty() || source->currency == home ||
            q.find(L"pound") != Str::npos) return {};
        target = home;
    }
    auto from = upper(source->currency), to = upper(target);
    if (from == to) return Result{display(source->value), to};
    auto a = rates.find(source->currency), b = rates.find(target);
    if (a == rates.end() || b == rates.end()) return Result{L"", to, from};
    if (!(a->second > 0 && b->second > 0)) return {};
    double value = source->value * b->second / a->second;
    if (!std::isfinite(value)) return {};
    return Result{display(value), to, from, source->digits.empty() ? L"1" : source->digits};
}
}
