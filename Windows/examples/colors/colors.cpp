#include <windows.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <string>

using namespace winrt::Windows::Data::Json;
namespace {
struct Accent {
    const wchar_t* name;
    const wchar_t* hex;
};
constexpr Accent colors[] = {{L"Blue", L"#499DFF"}, {L"Purple", L"#C891FA"}, {L"Teal", L"#4ED3DA"},
                             {L"Red", L"#FF635D"}, {L"Green", L"#44C889"}, {L"Gold", L"#E4B575"}};

bool receive(char* out, DWORD bytes) {
    while (bytes) {
        DWORD count = 0;
        if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), out, bytes, &count, nullptr) || !count) return false;
        out += count;
        bytes -= count;
    }
    return true;
}
void send(const JsonObject& obj) {
    auto bytes = winrt::to_string(obj.Stringify());
    DWORD n = DWORD(bytes.size()), written = 0;
    bytes.insert(0, reinterpret_cast<char*>(&n), 4);
    if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes.data(), DWORD(bytes.size()), &written, nullptr)
        || written != bytes.size()) throw winrt::hresult_error(E_FAIL);
}
void render() {
    auto view = JsonObject::Parse(LR"({"type":"render","revision":1,"ui":{"type":"list","sections":[{"items":[]}]}})");
    auto rows = view.GetNamedObject(L"ui").GetNamedArray(L"sections").GetObjectAt(0).GetNamedArray(L"items");
    for (auto accent : colors) {
        auto row = JsonObject::Parse(LR"({"actions":[{"title":"Copy Hex"}]})");
        auto id = JsonValue::CreateStringValue(accent.hex);
        row.Insert(L"id", id);
        row.Insert(L"title", JsonValue::CreateStringValue(accent.name));
        row.Insert(L"subtitle", id);
        row.GetNamedArray(L"actions").GetObjectAt(0).Insert(L"id", id);
        rows.Append(row);
    }
    send(view);
}
void interact() {
    DWORD length = 0;
    while (receive(reinterpret_cast<char*>(&length), 4) && length && length <= 1048576) {
        std::string bytes(length, 0);
        if (!receive(bytes.data(), length)) break;
        auto msg = JsonObject::Parse(winrt::to_hstring(bytes));
        auto type = msg.GetNamedString(L"type");
        if (type == L"stop") break;
        if (type == L"start" && msg.GetNamedString(L"command") == L"browse") render();
        if (type == L"event") {
            auto input = msg.GetNamedObject(L"input");
            if (input.GetNamedString(L"type") != L"action") continue;
            for (auto accent : colors) {
                if (input.GetNamedString(L"action") != accent.hex) continue;
                auto copy = JsonObject::Parse(LR"({"type":"request","id":1,"call":{"type":"copy"}})");
                copy.GetNamedObject(L"call").Insert(L"text", JsonValue::CreateStringValue(accent.hex));
                send(copy);
            }
        }
        if (type == L"reply" && msg.GetNamedNumber(L"id") == 1 && !msg.HasKey(L"error"))
            send(JsonObject::Parse(LR"({"type":"request","id":2,"call":{"type":"hud","text":"Copied hex code"}})"));
    }
}
}
int wmain() {
    try {
        winrt::init_apartment();
        interact();
        return 0;
    } catch (...) {
        return 1;
    }
}
