#include "core.h"
#include <oleauto.h>

namespace tc {
namespace {
// Late binding keeps Outlook optional. Only attach to an application the user has opened.
struct Value {
    VARIANT v{};
    Value() = default;
    Value(const Value&) = delete;
    Value(Value&& other) noexcept : v(other.v) { VariantInit(&other.v); }
    ~Value() { VariantClear(&v); }
    explicit Value(const Str& text) {
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocString(text.c_str());
    }
    explicit Value(long number) {
        v.vt = VT_I4;
        v.lVal = number;
    }
    IDispatch* object() const { return v.vt == VT_DISPATCH ? v.pdispVal : nullptr; }
    Str text() const { return v.vt == VT_BSTR && v.bstrVal ? Str(v.bstrVal) : Str{}; }
};
Value invoke(IDispatch* object, const wchar_t* property, WORD mode = DISPATCH_PROPERTYGET,
             VARIANT* arg = nullptr) {
    Value result;
    if (!object) return result;
    auto name = const_cast<wchar_t*>(property);
    DISPID id = 0, put = DISPID_PROPERTYPUT;
    if (FAILED(object->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &id))) return result;
    DISPPARAMS args{};
    if (arg) {
        args.rgvarg = arg;
        args.cArgs = 1;
    }
    if (mode == DISPATCH_PROPERTYPUT) {
        args.rgdispidNamedArgs = &put;
        args.cNamedArgs = 1;
    }
    object->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, mode, &args, &result.v, nullptr, nullptr);
    return result;
}
Str outlookDate(time_t raw) {
    tm t{};
    localtime_s(&t, &raw);
    SYSTEMTIME st{WORD(t.tm_year + 1900), WORD(t.tm_mon + 1), 0, WORD(t.tm_mday), 0, 0, 0, 0};
    wchar_t buffer[96]{};
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &st, nullptr, buffer, 96);
    return buffer;
}
Items appointments() {
    Items result;
    CLSID app{};
    ComPtr<IUnknown> running;
    ComPtr<IDispatch> outlook;
    if (FAILED(CLSIDFromProgID(L"Outlook.Application", &app)) ||
        FAILED(GetActiveObject(app, nullptr, &running)) || FAILED(running.As(&outlook)))
        return result;
    auto session = invoke(outlook.Get(), L"Session");
    Value calendar(9L);
    auto folder = invoke(session.object(), L"GetDefaultFolder", DISPATCH_METHOD, &calendar.v);
    auto items = invoke(folder.object(), L"Items");
    Value start(Str(L"[Start]"));
    invoke(items.object(), L"Sort", DISPATCH_METHOD, &start.v);
    Value recurring;
    recurring.v.vt = VT_BOOL;
    recurring.v.boolVal = VARIANT_TRUE;
    invoke(items.object(), L"IncludeRecurrences", DISPATCH_PROPERTYPUT, &recurring.v);
    auto now = time(nullptr);
    Value filter(L"[Start] >= '" + outlookDate(now - 86400) + L"' AND [Start] < '" +
                 outlookDate(now + 91 * 86400) + L"'");
    auto range = invoke(items.object(), L"Restrict", DISPATCH_METHOD, &filter.v);
    for (int i = 0; i < 2048; ++i) {
        auto event = invoke(range.object(), i ? L"GetNext" : L"GetFirst", DISPATCH_METHOD);
        if (!event.object()) break;
        auto date = invoke(event.object(), L"Start");
        SYSTEMTIME st{};
        if (date.v.vt != VT_DATE || !VariantTimeToSystemTime(date.v.date, &st)) continue;
        auto title = invoke(event.object(), L"Subject").text().substr(0, 256);
        auto location = invoke(event.object(), L"Location").text();
        if (lower(location).find(L"https://") == Str::npos)
            location = invoke(event.object(), L"Body").text().substr(0, 32768);
        auto pos = lower(location).find(L"https://");
        Str url;
        if (pos != Str::npos) {
            url = location.substr(pos, location.find_first_of(L"\r\n\t <>\"", pos) - pos);
            if (!validEndpoint(url)) url.clear();
        }
        wchar_t stamp[40]{};
        swprintf_s(stamp, L"%04u-%02u-%02u %02u:%02u ", unsigned(st.wYear), unsigned(st.wMonth),
                   unsigned(st.wDay), unsigned(st.wHour), unsigned(st.wMinute));
        result.emplace_back(Kind::Event, L"ics:" + to_wstring(i), stamp + title, url, L"Outlook", url, 0xe787,
                            Theme::blue);
    }
    return result;
}
}
Items outlookEvents(time_t) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return {};
    auto result = appointments();
    CoUninitialize();
    return result;
}
}
