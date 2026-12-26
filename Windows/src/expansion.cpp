#include "core.h"

namespace tc {
namespace {
void CALLBACK valueChanged(HWINEVENTHOOK, DWORD, HWND field, LONG object, LONG, DWORD, DWORD) {
    if (!field || (object != OBJID_CLIENT && object != OBJID_WINDOW)) return;
    auto owner = FindWindowW(L"Tinycast.Windows.Palette", nullptr);
    DWORD pid = 0;
    if (owner && GetWindowThreadProcessId(owner, &pid) && pid == GetCurrentProcessId())
        PostMessageW(owner, keywordEvent, reinterpret_cast<WPARAM>(field), 0);
}
bool eligible(HWND field, bool fixture) {
    if (!IsWindow(field)) return false;
    DWORD pid = 0;
    auto thread = GetWindowThreadProcessId(field, &pid);
    GUITHREADINFO gui{};
    gui.cbSize = sizeof gui;
    if (fixture) {
        if (thread != GetCurrentThreadId()) return false;
    } else if (pid == GetCurrentProcessId() || !GetGUIThreadInfo(thread, &gui) || gui.hwndFocus != field ||
               GetAncestor(field, GA_ROOT) != GetForegroundWindow())
        return false;
    wchar_t cls[64]{};
    GetClassNameW(field, cls, 64);
    auto style = GetWindowLongPtrW(field, GWL_STYLE);
    if (_wcsicmp(cls, L"Edit") || (style & (ES_PASSWORD | ES_READONLY | WS_DISABLED))) return false;
    DWORD_PTR mask = 0;
    return SendMessageTimeoutW(field, EM_GETPASSWORDCHAR, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &mask) &&
           mask == 0;
}
}
void AppCore::configureExpansion() {
    keywords.clear();
    if (enabled(L"snippets") && enabled(L"expansion", false))
        for (auto& r : db.query("SELECT word,id FROM triggers")) keywords[r[0]] = r[1];
    if (keywords.empty() && expansionHook) {
        UnhookWinEvent(expansionHook);
        expansionHook = nullptr;
    }
    if (testing || desktopTest || keywords.empty() || expansionHook) return;
    expansionHook = SetWinEventHook(EVENT_OBJECT_VALUECHANGE, EVENT_OBJECT_VALUECHANGE, nullptr, valueChanged,
                                    0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!expansionHook) report(L"Could not enable keyword expansion");
}
void AppCore::expandKeyword(HWND field) {
    if (keywords.empty() || visible || !eligible(field, desktopTest)) return;
    // Standard native Edit controls only. Never keep a history of typed characters.
    auto send = [&](UINT message, WPARAM wp = 0, LPARAM lp = 0) -> int {
        DWORD_PTR result = 0;
        if (!SendMessageTimeoutW(field, message, wp, lp, SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &result))
            return -1;
        return int(result);
    };
    int pos = send(EM_GETSEL);
    if (pos == -1 || LOWORD(pos) != HIWORD(pos)) return;
    int end = LOWORD(pos);
    int line = send(EM_LINEFROMCHAR, end);
    int first = send(EM_LINEINDEX, line);
    if (line < 0 || first < 0 || end - first < 2 || end - first > 96 ||
        send(EM_LINELENGTH, end) != end - first)
        return;
    wchar_t buffer[98]{};
    buffer[0] = wchar_t(end - first);
    auto length = send(EM_GETLINE, line, reinterpret_cast<LPARAM>(buffer));
    if (length != end - first) return;
    View prefix(buffer, length);
    auto word = prefix.substr(prefix.find_last_of(L" \t") + 1);
    for (auto& [keyword, id] : keywords)
        if (word == keyword) {
            auto body = db.scalar("SELECT body FROM items WHERE id=? AND kind=?",
                                  {id, to_wstring(int(Kind::Snippet))});
            if (body.empty() || body.size() > 65536) return;
            // Interactive templates require the launcher, which handles selection and clipboard consent.
            if (body.find(L'{') != Str::npos) return;
            auto suffix = View(body).substr(body.find_last_of(L" \r\n\t") + 1);
            for (auto& k : keywords)
                if (suffix == k.first) return;
            if (!eligible(field, desktopTest) || send(EM_GETSEL) != pos) return;
            if (send(EM_SETSEL, end - keyword.size(), end) < 0) return;
            send(EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(body.c_str()));
            return;
        }
}
}
