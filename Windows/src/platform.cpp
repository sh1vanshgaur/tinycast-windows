#include "platform.h"
#include <shlobj.h>
#include <propkey.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <uiautomation.h>
#include <set>

namespace tc {
fs::path executable() {
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr, path, 32768);
    return path;
}
fs::path localFolder() {
    PWSTR p = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) return {};
    fs::path path(p);
    CoTaskMemFree(p);
    return path / L"Tinycast";
}
Str textOf(HWND w) {
    Str text(size_t(GetWindowTextLengthW(w)) + 1, 0);
    text.resize(GetWindowTextW(w, text.data(), int(text.size())));
    return text;
}
void eraseWord(HWND field) {
    DWORD start = 0, end = 0;
    SendMessageW(field, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    if (!end) return;
    auto text = textOf(field);
    if (end > text.size()) return;
    if (start == end) {
        while (start && iswspace(text[start - 1])) --start;
        auto category = [](wchar_t c) {
            if (iswspace(c)) return 0;
            if (iswalnum(c) || c == L'_' || (c >= 0x300 && c <= 0x36f)) return 1;
            if (IS_HIGH_SURROGATE(c) || IS_LOW_SURROGATE(c) || c == 0xfe0f || c == 0x200d) return 2;
            return 3;
        };
        if (start) {
            int type = category(text[start - 1]);
            while (start && category(text[start - 1]) == type) --start;
        }
    }
    if (start && start < text.size() && IS_LOW_SURROGATE(text[start]) && IS_HIGH_SURROGATE(text[start - 1]))
        --start;
    if (end < text.size() && IS_LOW_SURROGATE(text[end]) && IS_HIGH_SURROGATE(text[end - 1])) ++end;
    SendMessageW(field, EM_SETSEL, start, end);
    SendMessageW(field, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""));
}
Str when(const wchar_t* fmt, time_t time) {
    std::tm t{};
    wchar_t buf[128]{};
    if (!localtime_s(&t, &time)) wcsftime(buf, 128, fmt, &t);
    return buf;
}
Str keyName(int chord) {
    Str s;
    int mod = chord >> 8;
    if (mod & MOD_WIN) s += L"Win+";
    if (mod & MOD_CONTROL) s += L"Ctrl+";
    if (mod & MOD_ALT) s += L"Alt+";
    if (mod & MOD_SHIFT) s += L"Shift+";
    wchar_t key[64]{};
    UINT vk = chord & 255;
    auto scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    GetKeyNameTextW(LONG(((scan & 255) << 16) | (scan > 255 ? 1 << 24 : 0)), key, 64);
    return s + key;
}
Str processPath(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    auto path = processImagePath(h);
    CloseHandle(h);
    return path;
}
Str processImagePath(HANDLE process) {
    wchar_t path[4096];
    DWORD n = 4096;
    return QueryFullProcessImageNameW(process, 0, path, &n) ? Str(path, n) : Str{};
}
Box bounds(HWND w) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(w, &r);
    return {r.left, r.top, r.right - r.left, r.bottom - r.top};
}
Box area(HMONITOR monitor) {
    MONITORINFO i{};
    i.cbSize = sizeof i;
    if (!GetMonitorInfoW(monitor, &i))
        return {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    RECT r = i.rcWork;
    return {r.left, r.top, r.right - r.left, r.bottom - r.top};
}
void move(HWND w, Box b) {
    if (!IsWindow(w)) return;
    if (IsIconic(w) || IsZoomed(w)) ShowWindow(w, SW_RESTORE);
    RECT r{};
    GetWindowRect(w, &r);
    auto v = bounds(w);
    SetWindowPos(w, nullptr, b.x + r.left - v.x, b.y + r.top - v.y, b.w + (r.right - r.left) - v.w,
                 b.h + (r.bottom - r.top) - v.h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}
void bring(HWND w) {
    if (!IsWindow(w)) return;
    if (IsIconic(w)) ShowWindowAsync(w, SW_RESTORE);
    SetForegroundWindow(w);
}
bool launch(const Str& path, const Str& args, const wchar_t* verb, const Bytes& shellId) {
    if (path.empty()) return false;
    SHELLEXECUTEINFOW s{};
    s.cbSize = sizeof s;
    s.nShow = SW_SHOWNORMAL;
    s.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    s.lpFile = path.c_str();
    s.lpVerb = verb;
    s.lpParameters = args.empty() ? nullptr : args.c_str();
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (!shellId.empty()) {
        s.fMask |= SEE_MASK_IDLIST;
        s.lpIDList = const_cast<unsigned char*>(shellId.data());
        s.lpFile = nullptr;
    } else if (path.rfind(L"::{", 0) == 0 || path.rfind(L"shell:AppsFolder", 0) == 0) {
        if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr))) return false;
        s.fMask |= SEE_MASK_IDLIST;
        s.lpIDList = pidl;
        s.lpFile = nullptr;
    }
    bool ok = ShellExecuteExW(&s) != FALSE;
    CoTaskMemFree(pidl);
    return ok;
}
bool keys(std::initializer_list<WORD> chord) {
    std::vector<INPUT> seq;
    for (auto vk : chord) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = vk;
        seq.push_back(input);
    }
    for (auto i = chord.end(); i != chord.begin();) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = *--i;
        input.ki.dwFlags = KEYEVENTF_KEYUP;
        seq.push_back(input);
    }
    return SendInput(UINT(seq.size()), seq.data(), sizeof(INPUT)) == seq.size();
}

Items apps() {
    Items result;
    std::set<Str> seen;
    auto add = [&](const Str& name, const Str& path, IShellItem* entry = nullptr) {
        if (name.empty() || path.empty() || !seen.insert(lower(name)).second) return;
        auto& app = result.emplace_back(Kind::App, L"app:" + path, name, path, L"Application", L"", 0xe71d);
        ComPtr<IShellItem2> properties;
        if (entry)
            entry->QueryInterface(IID_PPV_ARGS(&properties));
        else
            SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&properties));
        auto field = [&](const PROPERTYKEY& key) {
            PWSTR value = nullptr;
            Str result;
            if (properties && SUCCEEDED(properties->GetString(key, &value)) && value) result = value;
            CoTaskMemFree(value);
            return result;
        };
        auto info = std::make_shared<AppIdentity>();
        auto file = field(PKEY_Link_TargetParsingPath);
        if (file.empty()) file = path;
        if (file.size() > 3 && file[1] == L':' && lower(fs::path(file).extension().wstring()) == L".exe")
            info->path = lower(file);
        info->appId = field(PKEY_AppUserModel_ID);
        if (!info->path.empty() || !info->appId.empty()) app.identity = std::move(info);
        PIDLIST_ABSOLUTE id = nullptr;
        if (entry && SUCCEEDED(SHGetIDListFromObject(entry, &id))) {
            auto data = reinterpret_cast<unsigned char*>(id);
            app.shellId.assign(data, data + ILGetSize(id));
            CoTaskMemFree(id);
        }
    };
    ComPtr<IShellItem> root;
    ComPtr<IEnumShellItems> children;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&root))) &&
        SUCCEEDED(root->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&children)))) {
        ComPtr<IShellItem> child;
        while (children->Next(1, child.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
            PWSTR title = nullptr, path = nullptr;
            if (SUCCEEDED(child->GetDisplayName(SIGDN_NORMALDISPLAY, &title)) &&
                SUCCEEDED(child->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &path)))
                add(title,
                    (wcsncmp(path, L"::{", 3) == 0 || wcsncmp(path, L"shell:", 6) == 0 ||
                     (wcslen(path) > 2 && path[1] == L':' && path[2] == L'\\'))
                        ? Str(path)
                        : L"shell:AppsFolder\\" + Str(path),
                    child.Get());
            CoTaskMemFree(path);
            CoTaskMemFree(title);
        }
    }
    for (auto folder : {FOLDERID_Programs, FOLDERID_CommonPrograms}) {
        PWSTR path = nullptr;
        if (FAILED(SHGetKnownFolderPath(folder, 0, nullptr, &path))) continue;
        std::error_code ec;
        fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end;
        CoTaskMemFree(path);
        for (; !ec && it != end; it.increment(ec)) {
            auto& file = it->path();
            if (lower(file.extension().wstring()) == L".lnk") add(file.stem().wstring(), file.wstring());
        }
    }
    std::sort(result.begin(), result.end(), [](auto& a, auto& b) { return a.name < b.name; });
    return result;
}
Items windows() {
    Items out;
    EnumWindows(
        [](HWND w, LPARAM context) -> BOOL {
            if (!IsWindowVisible(w) || (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ||
                GetWindow(w, GW_OWNER) || w == GetShellWindow())
                return TRUE;
            DWORD cloaked = 0, pid = 0;
            DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            GetWindowThreadProcessId(w, &pid);
            if (cloaked || pid == GetCurrentProcessId()) return TRUE;
            auto title = textOf(w);
            if (title.empty()) return TRUE;
            auto path = processPath(w);
            auto name = fs::path(path).stem().wstring();
            reinterpret_cast<Items*>(context)->emplace_back(
                Kind::Switch, to_wstring(reinterpret_cast<UINT_PTR>(w)), title, path, name, name, 0xe737);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&out));
    return out;
}
namespace {
void walkMenu(HMENU menu, const Str& parent, Items& out, int depth) {
    if (!menu || depth > 8) return;
    for (int i = 0; i < GetMenuItemCount(menu) && out.size() < 1000; ++i) {
        MENUITEMINFOW info{};
        wchar_t buf[512]{};
        info.cbSize = sizeof info;
        info.fMask = MIIM_STRING | MIIM_ID | MIIM_SUBMENU | MIIM_STATE;
        info.dwTypeData = buf;
        info.cch = 511;
        if (!GetMenuItemInfoW(menu, UINT(i), TRUE, &info) || (info.fState & MFS_DISABLED)) continue;
        Str label = replace(split(buf, L'\t')[0], L"&", L"");
        if (label.empty()) continue;
        if (info.hSubMenu)
            walkMenu(info.hSubMenu, parent.empty() ? label : parent + L" › " + label, out, depth + 1);
        else
            out.emplace_back(Kind::Menu, to_wstring(info.wID), label, L"", parent, parent, 0xe700);
    }
}
}
Items menus(HWND window) {
    Items result;
    walkMenu(GetMenu(window), {}, result, 0);
    return result;
}
bool invokeMenu(HWND window, const Item& item) {
    if (!IsWindow(window)) return false;
    for (auto& entry : menus(window)) {
        if (entry.id == item.id && entry.title == item.title && entry.detail == item.detail)
            return PostMessageW(window, WM_COMMAND, WPARAM(integer(entry.id)), 0) != FALSE;
    }
    return false;
}
Items emojiData(int tone) {
    static const Values categories = {{L"sp", L"Smileys & People"}, {L"an", L"Animals & Nature"},
                                      {L"fd", L"Food & Drink"},     {L"ac", L"Activity"},
                                      {L"tp", L"Travel & Places"},  {L"ob", L"Objects"},
                                      {L"sy", L"Symbols"},          {L"fl", L"Flags"}};
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_RCDATA);
    if (!resource) return {};
    auto bytes = static_cast<const char*>(LockResource(LoadResource(nullptr, resource)));
    auto text = wide(std::string_view(bytes, SizeofResource(nullptr, resource)));
    Items out;
    for (auto& line : split(text, L'\n')) {
        auto f = split(trim(line), L'|');
        if (line.rfind(L"//", 0) == 0 || f.size() != 5 || f[0].empty() || f[0].size() > 64 || f[1].empty())
            continue;
        Str glyph = f[0];
        if (tone >= 1 && tone <= 5 && f[3] == L"1") {
            size_t pos = IS_HIGH_SURROGATE(glyph[0]) ? 2 : 1;
            if (pos <= glyph.size())
                glyph.replace(pos, glyph[pos] == 0xfe0f ? 1 : 0,
                              Str{wchar_t(0xd83c), wchar_t(0xdffa + tone)});
        }
        auto cat = categories.find(f[2]);
        Str group = cat == categories.end() ? L"Symbols" : cat->second;
        out.emplace_back(Kind::Emoji, L"emoji:" + f[0], f[1], glyph, group,
                         group + L" " + f[4] + L" " + glyph);
    }
    return out;
}
Str selectedText(HWND window) {
    ComPtr<IUIAutomation> api;
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationTextPattern> pattern;
    ComPtr<IUIAutomationTextRangeArray> selections;
    ComPtr<IUIAutomationTextRange> range;
    int pid = 0;
    DWORD ownerPid = 0;
    BOOL password = TRUE;
    GetWindowThreadProcessId(window, &ownerPid);
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&api))) ||
        FAILED(api->GetFocusedElement(&element)) || !element || FAILED(element->get_CurrentProcessId(&pid)) ||
        DWORD(pid) != ownerPid || FAILED(element->get_CurrentIsPassword(&password)) || password ||
        FAILED(element->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern))) || !pattern ||
        FAILED(pattern->GetSelection(&selections)) || !selections ||
        FAILED(selections->GetElement(0, &range)) || !range)
        return {};
    BSTR b = nullptr;
    Str s;
    if (SUCCEEDED(range->GetText(32768, &b)) && b) s = b;
    SysFreeString(b);
    return s;
}
}
