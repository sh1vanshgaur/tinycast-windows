#include "core.h"
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <clocale>

namespace tc {
namespace {
constexpr auto className = L"Tinycast.Windows.Palette";
UINT restartExplorer = 0;
bool held(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

LRESULT CALLBACK paletteProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto core = reinterpret_cast<AppCore*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        core = static_cast<AppCore*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        core->hwnd = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(core));
    }
    return core ? core->event(msg, wp, lp) : DefWindowProcW(w, msg, wp, lp);
}
LRESULT CALLBACK editProc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto& app = *reinterpret_cast<AppCore*>(data);
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;
    if (msg == WM_CHAR && wp == 0x7f) {
        eraseWord(w);
        return 0;
    }
    if (msg == WM_CONTEXTMENU || (app.secretField && (msg == WM_COPY || msg == WM_CUT))) return 0;
    // Text edits already repaint through EN_CHANGE. Only navigation can move
    // the selection without changing the text.
    bool moves = msg == WM_KEYDOWN && (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_HOME || wp == VK_END);
    if (moves || msg == WM_CHAR) app.caret = true;
    if (msg == WM_CHAR && wp == VK_SPACE && app.blockSpace) return 0;
    if (msg == WM_CHAR) app.blockSpace = false;
    if (app.looking && app.lookSpace && app.action < 0 && msg == WM_CHAR && wp > 32) {
        app.lookSpace = false;
        app.muted = true;
        SendMessageW(w, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L" "));
        app.muted = false;
    }
    auto result = DefSubclassProc(w, msg, wp, lp);
    if (moves && app.visible) app.draw();
    return result;
}
}
void AppCore::tray(bool add) {
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof icon;
    icon.hWnd = hwnd;
    icon.uID = 1;
    icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    icon.uCallbackMessage = trayEvent;
    icon.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    wcscpy_s(icon.szTip, L"Tinycast");
    Shell_NotifyIconW(add ? NIM_ADD : NIM_DELETE, &icon);
    if (add) updateTrayTip();
}
void AppCore::updateTrayTip() {
    if (testing) return;
    Str title = L"Tinycast";
    if (activeChord) title += L" (" + keyName(activeChord) + L")";
    SetWindowTextW(hwnd, title.c_str());
    if (desktopTest) return;
    if (startWithoutClipboard) title += L"\n" + tr(L"Clipboard history paused for this session");
    if (!nextMeeting.empty()) title += L"\n" + nextMeeting;
    NOTIFYICONDATAW info{};
    info.cbSize = sizeof info;
    info.hWnd = hwnd;
    info.uID = 1;
    info.uFlags = NIF_TIP;
    wcsncpy_s(info.szTip, title.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &info);
}
bool AppCore::create(bool isolated) {
    testing = isolated;
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    cls.style = CS_DBLCLKS;
    cls.lpszClassName = isolated ? L"Tinycast.Windows.Test" : className;
    cls.lpfnWndProc = paletteProc;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, cls.lpszClassName, L"Tinycast",
                           WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
    if (!hwnd) return false;
    edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, -1100, 10, 1000, 32, hwnd,
                           nullptr, instance, nullptr);
    if (!edit) return false;
    SendMessageW(edit, EM_SETLIMITTEXT, 8192, 0);
    SetWindowSubclass(edit, editProc, 1, reinterpret_cast<DWORD_PTR>(this));
    if (!testing) {
        if (!desktopTest) folder = localFolder();
        if (folder.empty()) return false;
        std::error_code ec;
        fs::create_directories(folder / L"Notes", ec);
        if (ec) return false;
    }
    if (!db.open(testing ? fs::path(L":memory:") : folder / L"Tinycast.db") || !db.init()) return false;
    readSettings();
    if (capture && !history.open(testing ? fs::path(L":memory:") : folder / L"Clipboard.db")) capture = false;
    if (!testing) {
        if (!desktopTest && capture && !AddClipboardFormatListener(hwnd)) return false;
        if (!desktopTest) {
            restartExplorer = RegisterWindowMessageW(L"TaskbarCreated");
            tray(true);
            if (enabled(L"apps")) startScan();
        }
    }
    buildCatalog();
    services(true);
    refreshAlarms();
    if (!testing) readAgenda();
    if (!testing && enabled(L"settingsFile", false)) syncMirror(true);
    return true;
}
void AppCore::startScan() {
    if (appJob.valid()) return;
    appJob = std::async(std::launch::async, [w = hwnd] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        Items result = apps();
        CoUninitialize();
        PostMessageW(w, scanEvent, 0, 0);
        return result;
    });
}
void AppCore::startFiles() {
    if (fileJob.valid() || !pendingFiles) return;
    auto term = fileTerm();
    if (!term || term->empty()) return;
    fileTicket = serial.load();
    fileQuery = query;
    if (!fileIndex) fileIndex = std::make_shared<FileIndex>();
    fileJob = std::async(std::launch::async,
                         [this, ticket = fileTicket, q = std::move(*term), path = scope, index = fileIndex] {
                             Items result = index->search(path, q, serial, ticket, hwnd);
                             PostMessageW(hwnd, filesEvent, 0, 0);
                             return result;
                         });
}
void AppCore::show() {
    if (visible) {
        SetForegroundWindow(hwnd);
        SetFocus(edit);
        return;
    }
    if (!testing) {
        HWND previous = desktopTest ? GetActiveWindow() : GetForegroundWindow();
        if (previous && previous != hwnd) target = previous;
        running.clear();
        for (auto& win : windows()) {
            running.insert(lower(win.detail));
            if (!win.value.empty()) running.insert(lower(win.value));
        }
    }
    KillTimer(hwnd, timerGraphics);
    updateCards();
    pasteLeft = 0;
    KillTimer(hwnd, timerPaste);
    visible = true;
    caret = true;
    backStack.clear();
    screen = Screen::Home;
    setQuery(L"");
    filter();
    resize(true);
    BOOL motion = FALSE;
    if (animations && canvas && !testing &&
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &motion, 0) && motion &&
        SetTimer(hwnd, timerFade, 16, nullptr)) {
        animationStart = GetTickCount64();
        canvas->opacity = 165;
    }
    draw();
    if (!testing) {
        ShowWindow(hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(hwnd);
        SetFocus(edit);
        SetTimer(hwnd, timerCaret, 530, nullptr);
        SetTimer(hwnd, timerWidgets, 15000, nullptr);
    }
}
void AppCore::animate() {
    auto elapsed = GetTickCount64() - animationStart;
    if (!canvas || !visible || !animationStart || elapsed >= 90) {
        KillTimer(hwnd, timerFade);
        animationStart = 0;
    }
    if (!canvas || !visible) return;
    float remaining = animationStart ? 1.f - float(elapsed) / 90.f : 0.f;
    canvas->opacity = BYTE(255.f - 90.f * remaining * remaining);
    canvas->present(hwnd);
}
void AppCore::hide(bool restore) {
    if (!visible) return;
    stopExtension();
    if (pendingTool) {
        pendingTool->respond(false);
        pendingTool.reset();
    }
    visible = false;
    if (screen == Screen::Welcome) db.set(L"welcomed", L"1");
    historyPosition = -1;
    searchDraft.clear();
    closeLook();
    stopFiles();
    KillTimer(hwnd, timerCaret);
    animationStart = 0;
    KillTimer(hwnd, timerFade);
    KillTimer(hwnd, timerWidgets);
    KillTimer(hwnd, timerCountdown);
    KillTimer(hwnd, timerDictionary);
    if (!testing) {
        ShowWindow(hwnd, SW_HIDE);
        if (restore && IsWindow(target)) bring(target);
    }
    setQuery(L"");
    SendMessageW(edit, EM_SETPASSWORDCHAR, 0, 0);
    SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
    canvas.reset();
    // A short grace period avoids repeated font startup for quick reopens.
    if (!SetTimer(hwnd, timerGraphics, 2000, nullptr)) {
        textFactory.Reset();
        graphicsFactory.Reset();
        recentPanel = {};
    }
    // Keep at most one screen of emoji rasters when the launcher is hidden.
    if (glyphs.cells.size() > 64) {
        std::map<Str, Bitmap> warm;
        if (screen == Screen::Emoji) {
            for (auto& row : rows) {
                if (row.y + row.height <= offset) continue;
                if (row.y - offset >= listBottom() - listTop() + 6 || warm.size() >= 64) break;
                auto cell = glyphs.cells.extract(row.item.value);
                if (!cell.empty()) warm.insert(std::move(cell));
            }
        }
        // If the grid was left via Back or a search, keep the remaining
        // cached cells up to the same limit instead of purging the entire grid.
        while (warm.size() < 64 && !glyphs.cells.empty())
            warm.insert(glyphs.cells.extract(glyphs.cells.begin()));
        glyphs.cells.swap(warm);
    }
    screen = Screen::Home;
    std::vector<Row>().swap(rows);
    Items().swap(source);
    quitTargets.clear();
    inlineQuit = false;
    Items().swap(found);
    Str().swap(preview);
    previewId.clear();
    bitmap = {};
    allActions.clear();
    actions.clear();
    options.clear();
    widget = choice = -1;
    forceExpanded = false;
    action = -1;
    hover = -1;
    anchor = -1;
    backStack.clear();
    submit = {};
    notice.clear();
    secretField = false;
    selection.clear();
    Str().swap(prompt);
    std::vector<ChatLine>().swap(transcript);
    lastAnswer = {};
    previewBlock = {};
    previewScroll = previewMax = 0;
    Str().swap(aiResponse);
    ocrDestination.clear();
}
void AppCore::toggle() {
    if (visible)
        hide();
    else
        show();
}
void AppCore::report(const Str& message) {
    if (testing || desktopTest) {
        notice = message;
        return;
    }
    if (visible && !collapsed()) {
        notice = message;
        SetTimer(hwnd, timerReport, 3000, nullptr);
        draw();
        return;
    }
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof n;
    n.hWnd = hwnd;
    n.uID = 1;
    n.uFlags = NIF_INFO;
    wcscpy_s(n.szInfoTitle, L"Tinycast");
    wcsncpy_s(n.szInfo, message.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}
void AppCore::clipboardChanged() {
    if (!(desktopTest ? history.insert(0, testClipboard) : history.capture(hwnd))) {
        SetTimer(hwnd, timerClip, 100, nullptr);
        return;
    }
    KillTimer(hwnd, timerClip);
    if (!desktopTest && enabled(L"ocr", false)) indexImage();
    if (visible && screen == Screen::Clipboard && action < 0 &&
        (desktopTest || GetClipboardOwner() != hwnd)) {
        Str keep = selected && current() ? current()->id : Str{};
        previewId.clear();
        loadSource();
        filter();
        for (size_t i = 0; !keep.empty() && i < rows.size(); ++i)
            if (rows[i].item.id == keep) {
                select(int(i));
                return;
            }
        draw();
    }
}
void AppCore::paste() {
    hide();
    SetTimer(hwnd, timerPaste, 90, nullptr);
}
LRESULT AppCore::event(UINT msg, WPARAM wp, LPARAM lp) {
    if (restartExplorer && msg == restartExplorer && !testing) {
        tray(true);
        return 0;
    }
    if ((msg >= extScanEvent && msg <= calendarWatchEvent) || (msg == WM_TIMER && wp >= timerExt))
        if (serviceEvent(msg, wp)) return 0;
    switch (msg) {
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC && !testing) {
            readAgenda();
            refreshAlarms();
        }
        return TRUE;
    case WM_TIMECHANGE:
        if (db.connection) refreshAlarms();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && visible && !modal)
            hide(false);
        else if (LOWORD(wp) != WA_INACTIVE && edit)
            SetFocus(edit);
        return 0;
    case keywordEvent:
        if (expansionHook && !visible && !modal) expandKeyword(reinterpret_cast<HWND>(wp));
        return 0;
    case WM_SETCURSOR:
        if (visible && canvas) {
            POINT p{};
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            float x = float(p.x) / scale - Theme::shadow, y = float(p.y) / scale - Theme::shadow;
            auto cursor = IDC_ARROW;
            for (auto& hit : hits)
                if (hit.rect.contains(x, y)) cursor = hit.click == Click::Field ? IDC_IBEAM : IDC_HAND;
            SetCursor(LoadCursorW(nullptr, cursor));
            return TRUE;
        }
        break;
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        float x = float(p.x) / scale - Theme::shadow, y = float(p.y) / scale - Theme::shadow;
        if (x < 0 || x > 750 || y < 0 || y > panelHeight) return HTTRANSPARENT;
        if (y < 7 || (y < 48 && x > 43 && x < 600 && query.empty() && screen == Screen::Home))
            return HTCAPTION;
        return HTCLIENT;
    }
    case WM_EXITSIZEMOVE: {
        RECT r{};
        GetWindowRect(hwnd, &r);
        originX = r.left + int(scale * Theme::shadow);
        originY = r.top + int(scale * Theme::shadow);
        resize();
        draw();
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        if (db.connection && db.get(L"theme") == L"System") {
            readSettings();
            resize();
            draw();
        }
        break;
    case WM_COMMAND:
        if (!muted && edit && reinterpret_cast<HWND>(lp) == edit && HIWORD(wp) == EN_CHANGE) changed();
        return 0;
    case WM_HOTKEY:
        if (modal || (wp != 1 && visible && (submit || action >= 0))) return 0;
        if (wp == 1)
            toggle();
        else if (auto it = hotkeys.find(int(wp)); it != hotkeys.end()) {
            Str id = it->second;
            show();
            run(id);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (hover >= 0) {
            hover = -1;
            draw();
        }
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONUP:
        mouse(msg, float(GET_X_LPARAM(lp)) / scale - Theme::shadow,
              float(GET_Y_LPARAM(lp)) / scale - Theme::shadow);
        return 0;
    case WM_MOUSEWHEEL: {
        float delta = float(GET_WHEEL_DELTA_WPARAM(wp)) / 120;
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &point);
        if (action < 0 && (looking || (splitView() && float(point.x) / scale - Theme::shadow > 296))) {
            previewScroll = std::clamp(previewScroll - 60 * delta, 0.f, previewMax);
            draw();
            return 0;
        }
        hover = -1;
        if (action >= 0) {
            if (!actions.empty()) action = std::clamp(action - int(delta), 0, int(actions.size()) - 1);
        } else
            offset = std::clamp(
                offset - 60 * delta, 0.f,
                std::max(0.f, content - (screen == Screen::Chat ? 356.f : listBottom() - listTop())));
        draw();
        return 0;
    }
    case WM_TIMER:
        if (wp == timerRestart)
            checkRestart();
        else if (wp == timerFade)
            animate();
        else if (wp == timerCountdown) {
            if (visible && screen == Screen::Timers) draw();
        } else if (wp == timerWidgets) {
            if (hasWidgets()) {
                updateCards();
                draw();
            } else if (visible && currencyCard && currencyCard->updateCaption(language, time(nullptr)))
                draw();
        } else if (wp == timerCaret) {
            caret = !caret;
            if (visible && canvas && action < 0 && screen != Screen::Confirm && screen != Screen::Welcome)
                canvas->blink(hwnd, !testing, caret);
        } else {
            KillTimer(hwnd, wp);
            if (wp == timerGraphics && !visible) {
                textFactory.Reset();
                graphicsFactory.Reset();
                recentPanel = {};
            }
            if (wp == timerLayout && pendingLayout) {
                auto item = *pendingLayout;
                pendingLayout.reset();
                if (!visible && enabled(L"windows")) applyLayout(item, true);
            }
            if (wp == timerDictionary) define();
            if (wp == timerAgenda) readAgenda();
            if (wp == timerMirror) syncMirror();
            if (wp == timerWatch) invalidateFiles();
            if (wp == timerAlarm) refreshAlarms();
            if (wp == timerFiles) startFiles();
            if (wp == timerReport) {
                notice.clear();
                draw();
            }
            if (wp == timerClip && capture) clipboardChanged();
            if (wp == timerPaste && target && !visible) {
                if (desktopTest) {
                    if (GetWindowThreadProcessId(target, nullptr) == GetCurrentThreadId()) {
                        SendMessageW(target, EM_REPLACESEL, TRUE,
                                     reinterpret_cast<LPARAM>(testClipboard.c_str()));
                        DWORD end = 0;
                        SendMessageW(target, EM_GETSEL, 0, reinterpret_cast<LPARAM>(&end));
                        auto pos = std::max(0, int(end) - pasteLeft);
                        SendMessageW(target, EM_SETSEL, pos, pos);
                    }
                } else if (GetForegroundWindow() == target) {
                    keys({VK_CONTROL, 'V'});
                    for (int i = 0; i < pasteLeft && GetForegroundWindow() == target; ++i) keys({VK_LEFT});
                }
                pasteLeft = 0;
            }
        }
        return 0;
    case WM_CLIPBOARDUPDATE:
        if (capture && !testing) clipboardChanged();
        return 0;
    case trayEvent:
        if (lp == WM_LBUTTONUP)
            toggle();
        else if (lp == WM_RBUTTONUP) {
            show();
            menu(true);
        }
        return 0;
    case ocrEvent:
        finishImage();
        return 0;
    case iconsEvent:
        if (iconJob.valid()) finishIcons();
        return 0;
    case scanEvent:
        if (appJob.valid()) {
            installed = appJob.get();
            iconCache.clear();
            if (canvas) canvas->icons.clear();
            if (!enabled(L"apps")) Items().swap(installed);
            buildCatalog();
            if (visible && screen == Screen::Home) {
                filter();
                draw();
            }
        }
        return 0;
    case dictionaryEvent:
        if (definitionJob.valid()) {
            auto data = definitionJob.get();
            if (visible && screen == Screen::Dictionary) {
                if (lower(trim(query)) == lookup) {
                    source = std::move(data);
                    filter();
                    draw();
                } else
                    define();
            }
        }
        return 0;
    case mirrorEvent:
        if (mirror) {
            mirror.reset();
            SetTimer(hwnd, timerMirror, 240, nullptr);
        }
        return 0;
    case mirrorReady:
        finishMirror();
        return 0;
    case agendaEvent:
        if (agendaJob.valid()) {
            auto data = agendaJob.get();
            if (agendaPending) {
                readAgenda();
                return 0;
            }
            if (!agendaPath.empty()) {
                agenda = std::move(data);
                calendarTick(time(nullptr));
                if (visible && screen == Screen::Schedule && action < 0) {
                    loadSource();
                    filter();
                    draw();
                }
                if (visible && hasWidgets()) {
                    updateCards();
                    draw();
                }
            }
        }
        return 0;
    case watchEvent:
        if (visible && fileIndex) SetTimer(hwnd, timerWatch, 400, nullptr);
        return 0;
    case lookReady:
        finishLook();
        return 0;
    case filesEvent:
        if (fileJob.valid()) {
            Items data = fileJob.get();
            if (visible && fileTicket == serial.load() && query == fileQuery && fileTerm()) {
                found = std::move(data);
                pendingFiles = false;
                filter();
                draw();
            } else if (pendingFiles)
                startFiles();
        }
        return 0;
    case ratesEvent:
        finishRates();
        return 0;
    case deltaEvent:
        streamReply();
        return 0;
    case aiEvent:
        if (aiJob.valid()) {
            auto result = aiJob.get();
            auto completed = std::move(reply);
            if (!completed || completed->cancelled) return 0;
            if (!result.empty())
                db.exec("INSERT INTO messages VALUES(?,'assistant',?)", {activeChat, result});
            if (activeChat == chat && visible && screen == Screen::Chat) {
                setAnswer(result.empty()
                              ? L"Could not get a response. Check the URL, model and API key in Settings."
                              : std::move(result));
                draw();
            }
        }
        return 0;
    case secondEvent:
        show();
        return 0;
    case WM_COPYDATA: {
        auto data = reinterpret_cast<COPYDATASTRUCT*>(lp);
        if (data && data->dwData == 42 && data->cbData >= 2 && data->cbData <= 4096 &&
            data->cbData % 2 == 0 && data->lpData) {
            Str arg(static_cast<wchar_t*>(data->lpData), data->cbData / 2 - 1);
            if (enabled(L"protocol", false) && arg.rfind(L"tinycast://", 0) == 0) start(arg);
        }
        return TRUE;
    }
    case WM_CLOSE:
        hide();
        return 0;
    case WM_DESTROY:
        stopServices();
        mirror.reset();
        if (expansionHook) {
            UnhookWinEvent(expansionHook);
            expansionHook = nullptr;
        }
        if (reply) reply->cancelled = true;
        if (!testing) {
            if (!desktopTest) tray(false);
            RemoveClipboardFormatListener(hwnd);
        }
        ++serial;
        if (fileIndex) fileIndex->stopped = true;
        if (fileJob.valid()) fileJob.wait();
        if (!desktopTest) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
int AppCore::start(const Str& argument) {
    if (argument == L"--startup") return 0;
    show();
    if ((argument.empty() || startWithoutClipboard) && !enabled(L"welcomed", false))
        command(L"setup");
    else if (argument.rfind(L"tinycast://", 0) == 0)
        route(argument);
    return 0;
}

void AppCore::dispatch(MSG& msg) {
    if ((msg.hwnd == edit || msg.hwnd == hwnd) &&
        (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN)) {
        blockSpace = false;
        if ((screen == Screen::Confirm || inlineQuit) && msg.wParam == VK_RETURN && (msg.lParam & (1 << 30)))
            return;
        bool ctrl = held(VK_CONTROL), alt = held(VK_MENU), shift = held(VK_SHIFT);
        if (ctrl && !alt && msg.wParam == VK_BACK && screen != Screen::Record && screen != Screen::Confirm &&
            screen != Screen::Welcome && options.empty()) {
            caret = true;
            eraseWord(edit);
            return;
        }
        if (consumed(int(msg.wParam), ctrl, alt, shift)) {
            blockSpace = msg.wParam == VK_SPACE && current() && current()->kind == Kind::File;
            handleKey(int(msg.wParam), ctrl, alt, shift);
            return;
        }
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
}
int mainLoop(const Str& arg) {
    bool isolated = arg == L"--test";
    HANDLE lock = nullptr;
    if (!isolated) {
        lock = CreateMutexW(nullptr, FALSE, L"Local\\Tinycast.Windows");
        if (lock && GetLastError() == ERROR_ALREADY_EXISTS) {
            auto w = FindWindowW(className, nullptr);
            if (w) {
                DWORD pid = 0;
                GetWindowThreadProcessId(w, &pid);
                AllowSetForegroundWindow(pid);
                if (arg.rfind(L"tinycast://", 0) == 0) {
                    COPYDATASTRUCT data{42, DWORD((arg.size() + 1) * 2), const_cast<wchar_t*>(arg.c_str())};
                    SendMessageTimeoutW(w, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG,
                                        2000, nullptr);
                } else
                    PostMessageW(w, secondEvent, 0, 0);
            }
            CloseHandle(lock);
            return w ? 0 : 1;
        }
    }
    AppCore core;
    core.startWithoutClipboard = arg == L"--no-clipboard";
    if (!core.create(isolated)) return 1;
    if (isolated) return core.test();
    core.start(arg);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        core.dispatch(msg);
    }
    if (!core.updates.staged.file.empty() && core.enabled(L"updates", false))
        applyUpdate(core.updates.staged, core.db.get(L"updateKey"), executable());
    CloseHandle(lock);
    return 0;
}
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    setlocale(LC_CTYPE, "");
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (count == 3 && wcscmp(args[1], L"--test-service") == 0) {
        int value = tc::fixture(args[2]);
        LocalFree(args);
        return value;
    }
    if (count == 3 && wcscmp(args[1], L"--ocr") == 0) {
        HANDLE file = reinterpret_cast<HANDLE>(_wcstoui64(args[2], nullptr, 10));
        LocalFree(args);
        return tc::recognizeWorker(file);
    }
    if (count == 2 && wcscmp(args[1], L"--e2e") == 0) {
        LocalFree(args);
        return tc::desktopSuite();
    }
    auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int result = tc::mainLoop(count > 1 ? args[1] : L"");
    LocalFree(args);
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}
