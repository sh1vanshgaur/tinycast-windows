#include "core.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
namespace tc {
namespace {
using namespace winrt::Windows::Data::Json;
bool read(char* buffer, DWORD n) {
    while (n) {
        DWORD count = 0;
        if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), buffer, n, &count, nullptr) || !count) return false;
        n -= count;
        buffer += count;
    }
    return true;
}
bool emit(std::string bytes, bool framed = true) {
    if (framed) {
        DWORD n = DWORD(bytes.size());
        bytes.insert(0, reinterpret_cast<char*>(&n), 4);
    } else
        bytes += '\n';
    DWORD n = 0;
    return WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes.data(), DWORD(bytes.size()), &n, nullptr) &&
           n == bytes.size();
}
int respond(bool framed) {
    for (int iteration = 0; iteration < 30; ++iteration) {
        std::string data;
        if (framed) {
            DWORD n = 0;
            if (!read(reinterpret_cast<char*>(&n), 4) || n > 1048576) return 1;
            data.resize(n);
            if (!read(data.data(), n)) return 1;
        } else {
            char ch = 0;
            while (read(&ch, 1) && ch != '\n' && data.size() < 1048576) data += ch;
            if (data.empty()) return 0;
        }
        auto obj = JsonObject::Parse(wide(data));
        if (framed) {
            auto type = obj.GetNamedString(L"type");
            if (type == L"stop") return 0;
            if (type == L"start") {
                if (obj.GetNamedObject(L"arguments").GetNamedString(L"topic") != L"Test") return 2;
                emit(
                    R"({"type":"render","revision":2,"ui":{"type":"list","handlesSearch":true,"sections":[{"items":[{"title":"Inspect this","subtitle":"Ready","actions":[{"id":"go","title":"Continue"}]}]}]}})");
                emit(R"({"type":"render","revision":1,"ui":{"type":"detail","markdown":"stale"}})");
            } else if (type == L"event") {
                auto input = obj.GetNamedObject(L"input");
                if (input.GetNamedString(L"type") == L"search" && input.GetNamedString(L"text") == L"find")
                    emit(
                        R"({"type":"render","revision":3,"ui":{"type":"list","handlesSearch":true,"sections":[{"items":[{"title":"Search received","actions":[{"id":"go","title":"Continue"}]}]}]}})");
                else if (input.GetNamedString(L"action", L"") == L"go")
                    emit(
                        R"({"type":"render","revision":4,"ui":{"type":"form","fields":[{"type":"text","id":"name","title":"Name","value":"Taylor"}],"actions":[{"id":"save","title":"Save"}]}})");
                else if (input.GetNamedString(L"type") == L"submit" &&
                         input.GetNamedObject(L"values").GetNamedString(L"name") == L"Sam")
                    emit(
                        R"({"type":"render","revision":5,"ui":{"type":"detail","markdown":"Saved Sam","actions":[{"id":"grid","title":"Grid"}]}})");
                else if (input.GetNamedString(L"action", L"") == L"grid")
                    emit(
                        R"({"type":"render","revision":6,"ui":{"type":"grid","columns":3,"sections":[{"items":[{"title":"One"},{"title":"Two","actions":[{"id":"copy","title":"Copy"}]},{"title":"Three"}]}]}})");
                else if (input.GetNamedString(L"action", L"") == L"copy")
                    emit(
                        R"({"type":"request","id":9,"call":{"type":"copy","text":"Confirmed extension copy"}})");
            }
        } else {
            auto method = obj.GetNamedString(L"method");
            if (method == L"notifications/initialized") continue;
            std::string result;
            if (method == L"initialize")
                result =
                    R"({"protocolVersion":"2025-06-18","capabilities":{"tools":{}},"serverInfo":{"name":"test","version":"1"}})";
            else if (method == L"tools/list")
                result =
                    R"({"tools":[{"name":"echo","description":"Echo test","inputSchema":{"type":"object","properties":{"text":{"type":"string"}}}}]})";
            else if (method == L"tools/call" &&
                     obj.GetNamedObject(L"params").GetNamedObject(L"arguments").GetNamedString(L"text") ==
                         L"hello")
                result = R"({"content":[{"type":"text","text":"echo received"}]})";
            else
                return 2;
            emit("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(int(obj.GetNamedNumber(L"id"))) +
                     ",\"result\":" + result + "}",
                 false);
        }
    }
    return 0;
}
}
int fixture(const Str& mode) {
    if (mode == L"quit-fixture" || mode == L"tray-fixture") {
        wchar_t desk[128]{};
        DWORD needed = 0;
        if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desk, sizeof desk,
                                       &needed) || Str(desk).rfind(L"TinycastTest-", 0) != 0)
            return 2;
        if (mode == L"tray-fixture") {
            if (!CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"TrayDesk tool", WS_POPUP | WS_VISIBLE,
                                 0, 0, 100, 50, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr))
                return 3;
        } else {
            for (auto title : {L"Project notes", L"Draft document"})
                if (!CreateWindowExW(0, L"STATIC", title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 240, 120,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr))
                    return 3;
        }
        // Only the fixture timeout should stop the process. Controls can post their own timers.
        auto timeout = SetTimer(nullptr, 0, 30000, nullptr);
        if (!timeout) return 4;
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (!message.hwnd && message.message == WM_TIMER && message.wParam == timeout) break;
            DispatchMessageW(&message);
        }
        return 0;
    }
    if ((mode != L"extension" && mode != L"mcp") ||
        GetFileType(GetStdHandle(STD_INPUT_HANDLE)) != FILE_TYPE_PIPE)
        return 1;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int status = 1;
    try {
        status = respond(mode == L"extension");
    } catch (...) {
    }
    CoUninitialize();
    return status;
}
}
