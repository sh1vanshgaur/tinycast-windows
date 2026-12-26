#include "core.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <shlwapi.h>
#include <richedit.h>

namespace tc {
struct Editor {
    AppCore& core;
    Kind kind;
    Str id, title, initial;
    HWND window = nullptr, body = nullptr, save = nullptr, find = nullptr;
    HFONT font = nullptr;
    HBRUSH paper = nullptr;
    bool changed = false;
    HMODULE rich = nullptr;

    Str sourceText() const {
        if (!rich) return textOf(body);
        Str text(size_t(GetWindowTextLengthW(body)) + 1, 0);
        GETTEXTEX get{DWORD(text.size() * 2), GT_DEFAULT, 1200, nullptr, nullptr};
        auto size = SendMessageW(body, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&get),
                                 reinterpret_cast<LPARAM>(text.data()));
        text.resize(size_t(std::max<LRESULT>(0, size)));
        return text;
    }
    void decorate() {
        if (!rich || GetWindowTextLengthW(body) > 32768) return;
        auto text = sourceText();
        CHARRANGE old{};
        POINT scroll{};
        SendMessageW(body, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&old));
        SendMessageW(body, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
        auto events = SendMessageW(body, EM_SETEVENTMASK, 0, 0);
        SendMessageW(body, WM_SETREDRAW, FALSE, 0);
        auto style = [&](size_t a, size_t b, DWORD effect, LONG size, COLORREF color) {
            CHARFORMAT2W fmt{};
            fmt.cbSize = sizeof fmt;
            fmt.dwMask = CFM_BOLD | CFM_ITALIC | CFM_SIZE | CFM_COLOR;
            fmt.dwEffects = effect;
            fmt.yHeight = size;
            fmt.crTextColor = color;
            SendMessageW(body, EM_SETSEL, a, b);
            SendMessageW(body, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&fmt));
        };
        auto ink = core.light ? RGB(23, 23, 26) : RGB(232, 232, 235);
        style(0, text.size(), 0, 240, ink);
        size_t first = 0;
        while (first < text.size()) {
            auto end = std::min(text.find(L'\r', first), text.size());
            auto line = View(text).substr(first, end - first);
            auto prefix = line.find_first_not_of(L'#');
            if (prefix >= 1 && prefix <= 4 && prefix < line.size() && line[prefix] == L' ')
                style(first, end, CFE_BOLD, 440 - 40 * LONG(prefix), ink);
            else if (!line.empty() && line[0] == L'>')
                style(first, end, CFE_ITALIC, 240, core.light ? RGB(63, 92, 151) : RGB(157, 188, 248));
            else {
                for (size_t i = 0; i < line.size(); ++i) {
                    if (line[i] != L'*' && line[i] != L'\x60') continue;
                    bool code = line[i] == L'\x60';
                    bool bold = line.substr(i, 2) == L"**";
                    size_t n = bold ? 2 : 1;
                    auto stop = line.find(line.substr(i, n), i + n);
                    if (stop == View::npos || stop == i + n) continue;
                    style(first + i, first + stop + n,
                          code   ? 0
                          : bold ? CFE_BOLD
                                 : CFE_ITALIC,
                          240, code ? (core.light ? RGB(152, 83, 25) : RGB(241, 176, 95)) : ink);
                    i = stop + n - 1;
                }
            }
            first = end + 1;
        }
        SendMessageW(body, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&old));
        SendMessageW(body, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
        SendMessageW(body, WM_SETREDRAW, TRUE, 0);
        SendMessageW(body, EM_SETEVENTMASK, 0, events);
        InvalidateRect(body, nullptr, TRUE);
    }

    bool store() {
        auto content = rich ? replace(sourceText(), L"\r", L"\n") : textOf(body);
        if (kind == Kind::Note) {
            auto path = core.folder / L"Notes" / id;
            if (utf8(content).size() > 2097152 || !writeFile(path, content)) {
                SetWindowTextW(window, L"Could not save note — press Ctrl+S to retry");
                return false;
            }
            core.db.set(L"lastNote", id);
        } else if (kind == Kind::Text) {
            if (content.empty() ||
                !core.history.db.exec("UPDATE clips SET body=?,image=NULL WHERE rowid=? AND kind=0",
                                      {content, id}))
                return false;
            core.writeClipboard(content);
        } else {
            if (trim(content).empty()) return false;
            if ((kind == Kind::Snippet || kind == Kind::Link) &&
                !core.db
                     .scalar("SELECT id FROM items WHERE title=? COLLATE NOCASE AND kind=? AND id<>?",
                             {title, to_wstring(int(kind)), id})
                     .empty()) {
                SetWindowTextW(window, L"Name already used — choose another name");
                return false;
            }
            if (kind == Kind::Event && lower(content).find(L"https://") != 0) {
                SetWindowTextW(window, L"Enter an HTTPS meeting link");
                return false;
            }
            if (!core.saveItem(kind, id, title, content)) {
                SetWindowTextW(window, L"Could not save — press Ctrl+S to retry");
                return false;
            }
        }
        changed = false;
        SetWindowTextW(window, title.c_str());
        return true;
    }
    void resize() {
        RECT rc{};
        GetClientRect(window, &rc);
        int inset = find && IsWindowVisible(find) ? 42 : 0;
        MoveWindow(body, 16, 12 + inset, rc.right - 30, rc.bottom - (save ? 68 : 24) - inset, TRUE);
        if (save) MoveWindow(save, rc.right - 140, rc.bottom - 44, 126, 33, TRUE);
        if (find) MoveWindow(find, 16, 10, rc.right - 32, 31, TRUE);
    }
    void showFind(bool open) {
        ShowWindow(find, open ? SW_SHOW : SW_HIDE);
        resize();
        SetFocus(open ? find : body);
        if (open) SendMessageW(find, EM_SETSEL, 0, -1);
    }
    void search(bool next, bool reverse = false) {
        auto needle = lower(textOf(find));
        if (needle.empty()) return;
        DWORD a = 0, b = 0;
        SendMessageW(body, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
        auto text = lower(sourceText());
        size_t pos =
            reverse ? text.rfind(needle, a ? size_t(a) - 1 : Str::npos) : text.find(needle, next ? b : a);
        if (pos == Str::npos) pos = reverse ? text.rfind(needle) : text.find(needle);
        if (pos != Str::npos) {
            SendMessageW(body, EM_SETSEL, pos, pos + needle.size());
            SendMessageW(body, EM_SCROLLCARET, 0, 0);
        }
        SetWindowTextW(window, (pos == Str::npos ? title + L"  •  No matches" : title).c_str());
    }
    void headings() {
        auto text = sourceText();
        auto menu = CreatePopupMenu();
        if (!menu) return;
        std::vector<size_t> positions;
        size_t pos = 0;
        while (pos < text.size() && positions.size() < 100) {
            auto end = std::min(text.find(L'\r', pos), text.size());
            if (text[pos] == L'#') {
                auto name = trim(text.substr(pos, std::min<size_t>(end - pos, 90)));
                positions.push_back(pos);
                AppendMenuW(menu, MF_STRING, positions.size(), replace(name, L"&", L"&&").c_str());
            }
            pos = end + 1;
        }
        if (positions.empty()) AppendMenuW(menu, MF_GRAYED, 0, L"No headings in this note");
        POINT origin{12, 12};
        ClientToScreen(body, &origin);
        auto n = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, origin.x, origin.y, 0, window, nullptr);
        DestroyMenu(menu);
        if (n > 0 && size_t(n) <= positions.size()) {
            auto at = positions[n - 1];
            SendMessageW(body, EM_SETSEL, at, at);
            SendMessageW(body, EM_SCROLLCARET, 0, 0);
        }
    }
    static LRESULT CALLBACK field(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto& e = *reinterpret_cast<Editor*>(data);
        if ((w == e.find || !e.rich) && msg == WM_CHAR && wp == 0x7f) {
            eraseWord(w);
            return 0;
        }
        if (w == e.find) {
            if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
                e.showFind(false);
                return 0;
            }
            if (msg == WM_KEYDOWN && wp == VK_RETURN) {
                e.search(true, GetKeyState(VK_SHIFT) < 0);
                return 0;
            }
            if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;
            return DefSubclassProc(w, msg, wp, lp);
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
            PostMessageW(e.window, WM_CLOSE, 0, 0);
            return 0;
        }
        if (msg == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (e.kind == Kind::Note) {
                if (wp == 'F') {
                    e.showFind(true);
                    return 0;
                }
                if (wp == 'H') {
                    e.headings();
                    return 0;
                }
                if (wp == 'O') {
                    e.core.show();
                    e.core.run(L"search-notes");
                    return 0;
                }
                if (wp == 'N') {
                    e.core.show();
                    e.core.run(L"create-note");
                    return 0;
                }
                if (wp == 'Y') {
                    SendMessageW(w, EM_REDO, 0, 0);
                    return 0;
                }
            }
            if (wp == 'S' || wp == VK_RETURN) {
                PostMessageW(e.window, WM_COMMAND, 1, 0);
                return 0;
            }
            if (wp == 'A') {
                SendMessageW(w, EM_SETSEL, 0, -1);
                return 0;
            }
            if ((wp == 'B' || wp == 'I' || wp == 'K') && e.kind == Kind::Note) {
                DWORD a = 0, b = 0;
                SendMessageW(w, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
                Str delim = wp == 'B' ? L"**" : wp == 'K' ? L"\x60" : L"*";
                auto source = e.sourceText();
                if (b > source.size()) return 0;
                bool remove = a >= delim.size() && source.substr(a - delim.size(), delim.size()) == delim &&
                              source.substr(b, delim.size()) == delim;
                auto replacement = source.substr(a, b - a);
                if (remove) {
                    a -= DWORD(delim.size());
                    SendMessageW(w, EM_SETSEL, a, b + delim.size());
                } else
                    replacement = delim + replacement + delim;
                SendMessageW(w, EM_STOPGROUPTYPING, 0, 0);
                SendMessageW(w, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(replacement.c_str()));
                auto pad = remove ? 0 : delim.size();
                SendMessageW(w, EM_SETSEL, a + pad, a + replacement.size() - pad);
                SendMessageW(w, EM_STOPGROUPTYPING, 0, 0);
                return 0;
            }
        }
        if (msg == WM_CHAR && e.kind == Kind::Note && GetKeyState(VK_CONTROL) < 0 &&
            (wp == 2 || wp == 6 || wp == 8 || wp == 9 || wp == 11 || wp == 14 || wp == 15 || wp == 25))
            return 0;
        if (msg == WM_CHAR && (wp == 19 || wp == 1 || (wp == 13 && GetKeyState(VK_CONTROL) < 0))) return 0;
        return DefSubclassProc(w, msg, wp, lp);
    }
    static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
        auto e = reinterpret_cast<Editor*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            e = static_cast<Editor*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(e));
            e->window = w;
        }
        if (!e) return DefWindowProcW(w, msg, wp, lp);
        switch (msg) {
        case WM_CREATE: {
            BOOL dark = !e->core.light;
            DwmSetWindowAttribute(w, 20, &dark, sizeof dark);
            e->paper = CreateSolidBrush(dark ? RGB(29, 29, 32) : RGB(250, 250, 250));
            auto inst = GetModuleHandleW(nullptr);
            if (e->kind == Kind::Note)
                e->rich = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            e->body = CreateWindowExW(0, e->rich ? MSFTEDIT_CLASS : L"EDIT", L"",
                                      WS_VISIBLE | WS_CHILD | WS_VSCROLL | ES_AUTOVSCROLL | ES_MULTILINE |
                                          ES_WANTRETURN | ES_NOHIDESEL,
                                      0, 0, 0, 0, w, nullptr, inst, nullptr);
            if (!e->body) return -1;
            SetWindowSubclass(e->body, field, 1, reinterpret_cast<DWORD_PTR>(e));
            if (e->rich) {
                SendMessageW(e->body, EM_SETBKGNDCOLOR, 0, dark ? RGB(29, 29, 32) : RGB(250, 250, 250));
                SendMessageW(e->body, EM_SETEVENTMASK, 0, ENM_CHANGE);
            }
            e->font =
                CreateFontW(-MulDiv(16, GetDpiForWindow(w), 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
            SendMessageW(e->body, WM_SETFONT, reinterpret_cast<WPARAM>(e->font), TRUE);
            SendMessageW(e->body, EM_SETLIMITTEXT, 1048576, 0);
            SetWindowTextW(e->body, replace(replace(e->initial, L"\r\n", L"\n"), L"\n", L"\r\n").c_str());
            e->initial.clear();
            e->decorate();
            e->changed = false;
            if (e->kind == Kind::Note) {
                e->find = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, w,
                                          reinterpret_cast<HMENU>(2), inst, nullptr);
                SendMessageW(e->find, WM_SETFONT, reinterpret_cast<WPARAM>(e->font), TRUE);
                SendMessageW(e->find, EM_SETCUEBANNER, TRUE,
                             reinterpret_cast<LPARAM>(L"Find in note    Enter ↓    Shift+Enter ↑"));
                SetWindowSubclass(e->find, field, 2, reinterpret_cast<DWORD_PTR>(e));
            }
            if (e->kind != Kind::Note)
                e->save =
                    CreateWindowExW(0, L"BUTTON", L"Save   Ctrl+S", WS_VISIBLE | WS_CHILD | BS_DEFPUSHBUTTON,
                                    0, 0, 0, 0, w, reinterpret_cast<HMENU>(1), inst, nullptr);
            return 0;
        }
        case WM_SETFOCUS:
            SetFocus(e->body);
            return 0;
        case WM_SIZE: {
            e->resize();
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT r{};
            GetClientRect(w, &r);
            FillRect(reinterpret_cast<HDC>(wp), &r, e->paper);
            return TRUE;
        }
        case WM_CTLCOLOREDIT: {
            auto dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, e->core.light ? RGB(16, 16, 18) : RGB(228, 228, 231));
            SetBkColor(dc, e->core.light ? RGB(250, 250, 250) : RGB(29, 29, 32));
            return reinterpret_cast<LRESULT>(e->paper);
        }
        case WM_COMMAND:
            if (LOWORD(wp) == 2) {
                if (HIWORD(wp) == EN_CHANGE) e->search(false);
                return 0;
            }
            if (LOWORD(wp) == 1) {
                if (e->store() && e->kind != Kind::Note) DestroyWindow(w);
            } else if (HIWORD(wp) == EN_CHANGE) {
                e->changed = true;
                if (e->kind == Kind::Note) SetTimer(w, 1, 500, nullptr);
            }
            return 0;
        case WM_TIMER:
            KillTimer(w, 1);
            if (e->changed) {
                e->decorate();
                e->store();
            }
            return 0;
        case WM_CLOSE:
            if (e->kind == Kind::Note && e->changed && !e->store()) return 0;
            DestroyWindow(w);
            return 0;
        case WM_NCDESTROY:
            e->core.editors.erase(w);
            e->core.queueSync();
            DeleteObject(e->font);
            DeleteObject(e->paper);
            SetWindowLongPtrW(w, GWLP_USERDATA, 0);
            if (e->rich) FreeLibrary(e->rich);
            delete e;
            break;
        }
        return DefWindowProcW(w, msg, wp, lp);
    }
};

void AppCore::editor(Kind kind, const Str& id, const Str& title, const Str& body) {
    auto inst = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = inst;
    cls.lpszClassName = L"Tinycast.Windows.Editor";
    cls.lpfnWndProc = Editor::proc;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    RegisterClassW(&cls);
    for (auto w : editors) {
        auto existing = reinterpret_cast<Editor*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (existing && existing->id == id && existing->kind == kind) {
            hide(false);
            bring(w);
            return;
        }
    }
    if (kind == Kind::Note && body.empty()) {
        std::error_code ec;
        if (fs::file_size(folder / L"Notes" / id, ec) != 0 || ec) {
            report(L"Cannot open note. Check that it is readable and under 2 MiB.");
            return;
        }
    }
    auto e = new Editor{*this, kind, id, title, body};
    auto work = area(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));
    int width = int((kind == Kind::Note ? 440.f : 560.f) * scale);
    int height = int((kind == Kind::Note ? 260.f : 314.f) * scale);
    hide(false);
    auto w = CreateWindowExW(kind == Kind::Note ? WS_EX_TOPMOST | WS_EX_TOOLWINDOW : 0, cls.lpszClassName,
                             e->title.c_str(), WS_OVERLAPPEDWINDOW, work.x + (work.w - width) / 2,
                             work.y + (work.h - height) / 2, width, height, nullptr, nullptr, inst, e);
    if (w) {
        editors.insert(w);
        if (!testing) {
            ShowWindow(w, SW_SHOW);
            SetForegroundWindow(w);
            SetFocus(e->body);
        }
    } else
        report(L"Could not open editor");
}
void AppCore::author(Kind kind, Str id, Str title, Str body) {
    if (!id.empty()) {
        editor(kind, id, title, body);
        return;
    }
    if ((kind == Kind::Note && !enabled(L"notes")) || (kind == Kind::Snippet && !enabled(L"snippets")) ||
        (kind == Kind::Link && !enabled(L"quicklinks")) || (kind == Kind::Event && !enabled(L"calendar"))) {
        report(L"Enable this feature in Settings first");
        return;
    }
    if (kind == Kind::Script && !enabled(L"scripts", false)) {
        navigate(Screen::Settings, L"shell");
        return;
    }
    Str help =
        kind == Kind::QuickAction ? L"Quick Action name. Enter the instruction for the selected text next."
        : kind == Kind::Note      ? L"Note title"
        : kind == Kind::Link      ? L"Quicklink name. Add a URL or file path in the next window."
        : kind == Kind::Snippet   ? L"Snippet name. Use {clipboard}, {date} or {argument} in the template."
        : kind == Kind::Event
            ? L"Event date, time and title (YYYY-MM-DD HH:MM Title). Enter the meeting URL next."
            : L"Custom command name";
    dialog(help,
           kind == Kind::Note    ? when(L"Note %Y-%m-%d %H-%M-%S")
           : kind == Kind::Event ? when(L"%Y-%m-%d %H:%M ")
                                 : L"",
           [this, kind, body = std::move(body)](Str name) {
               name = trim(name);
               if (name.empty()) return;
               Str newId = guid();
               if (kind == Kind::Note) {
                   if (name.find_first_of(L"\\/:*?\"<>|") != Str::npos || name.size() > 150 || name == L"." ||
                       name == L"..") {
                       report(L"Invalid filename");
                       return;
                   }
                   newId = name + L".md";
                   auto file = folder / L"Notes" / newId;
                   HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);
                   if (h == INVALID_HANDLE_VALUE) {
                       report(L"Choose a different note title");
                       return;
                   }
                   CloseHandle(h);
                   db.set(L"lastNote", newId);
               }
               editor(kind, newId, name, body);
           });
}
bool AppCore::saveItem(Kind kind, const Str& id, const Str& title, const Str& body) {
    if (kind == Kind::Link && (body.find_first_of(L"\r\n") != Str::npos || trim(body).empty())) return false;
    if ((kind == Kind::Link || kind == Kind::Snippet) &&
        !db.scalar("SELECT id FROM items WHERE kind=? AND title=? COLLATE NOCASE AND id<>?",
                   {to_wstring(int(kind)), title, id})
             .empty())
        return false;
    if (!db.exec("INSERT OR REPLACE INTO items VALUES(?,?,?,?)", {id, to_wstring(int(kind)), title, body})) {
        report(L"Could not save entry");
        return false;
    }
    if (kind == Kind::Event) calendarTick(time(nullptr));
    queueSync();
    buildCatalog();
    if (visible) {
        loadSource();
        filter();
        draw();
    }
    return true;
}

}

namespace tc {
bool AppCore::noteBusy(const Str& id) {
    for (auto w : editors) {
        auto e = reinterpret_cast<Editor*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (e && e->kind == Kind::Note && lower(e->id) == lower(id)) return true;
    }
    return false;
}
void AppCore::moveNote(Item item, bool restore) {
    if (noteBusy(item.id)) {
        report(L"Close this note first");
        return;
    }
    auto dest = folder / (restore ? L"Notes" : L"Trash");
    std::error_code ec;
    fs::create_directories(dest, ec);
    auto path = dest / item.id;
    if (!restore && fs::exists(path, ec)) path = dest / (item.title + when(L" %Y-%m-%d %H-%M-%S.md"));
    if (!MoveFileW(item.value.c_str(), path.c_str())) {
        report(L"Name already exists or file is busy");
        return;
    }
    if (!restore && db.get(L"lastNote") == item.id) db.set(L"lastNote", {});
    refresh();
    report(restore ? L"Restored to Notes" : L"Moved to Recently Deleted");
}
void AppCore::renameItem(Item item) {
    dialog(L"Rename “" + item.title + L"”", item.title, [this, item](Str title) {
        title = trim(title);
        if (title.empty() || title == item.title) return;
        if (item.kind == Kind::Note) {
            auto name = title + L".md";
            if (noteBusy(item.id) || title.size() > 150 || title.find_first_of(L"\\/:*?\"<>|") != Str::npos ||
                !MoveFileW(item.value.c_str(), (folder / L"Notes" / name).c_str())) {
                report(L"Close the note and choose an unused filename");
                return;
            }
            if (db.get(L"lastNote") == item.id) db.set(L"lastNote", name);
        } else if (!saveItem(item.kind, item.id, title,
                             db.scalar("SELECT body FROM items WHERE id=?", {item.id}))) {
            report(L"Choose an unused name");
            return;
        }
        refresh();
    });
}
}
