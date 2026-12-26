#include "core.h"

namespace tc {
void AppCore::registerKeys() {
    if (testing) return;
    UnregisterHotKey(hwnd, 1);
    for (auto& pair : hotkeys) UnregisterHotKey(hwnd, pair.first);
    hotkeys.clear();
    auto bindOne = [&](int id, int chord) {
        return RegisterHotKey(hwnd, id, UINT(chord >> 8) | MOD_NOREPEAT, chord & 255) != FALSE;
    };
    int chord = integer(db.get(L"hotkey"), defaultChord);
    int previous = activeChord;
    activeChord = 0;
    const int choices[]{chord, ((MOD_CONTROL | MOD_ALT) << 8) | VK_SPACE,
                        ((MOD_CONTROL | MOD_SHIFT) << 8) | VK_SPACE, ((MOD_ALT | MOD_SHIFT) << 8) | 'T'};
    for (auto candidate : choices) {
        if (candidate != chord && std::any_of(ranking.begin(), ranking.end(), [&](const auto& pair) {
                return pair.second.chord == candidate;
            }))
            continue;
        if (bindOne(1, candidate)) {
            activeChord = candidate;
            break;
        }
    }
    updateTrayTip();
    if (activeChord != chord && (activeChord != previous || !previous))
        report(activeChord ? L"Shortcut busy. Use " + keyName(activeChord) + L"."
                           : L"Shortcut unavailable. Use the tray icon to set a new shortcut.");
    int next = 2;
    for (auto& item : catalog) {
        int key = rank(item.id).chord;
        if (key && bindOne(next, key)) hotkeys[next++] = item.id;
    }
}
void AppCore::record(const Str& id) {
    recordId = id;
    navigate(Screen::Record);
}
void AppCore::bind(int chord) {
    if (chord &&
        chord == (recordId.empty() ? integer(db.get(L"hotkey"), defaultChord) : rank(recordId).chord)) {
        back();
        return;
    }
    if (chord && !testing) {
        if (!RegisterHotKey(hwnd, 0x3fff, UINT(chord >> 8) | MOD_NOREPEAT, chord & 255)) {
            report(L"That shortcut is already in use");
            return;
        }
        UnregisterHotKey(hwnd, 0x3fff);
    }
    if (recordId.empty())
        db.set(L"hotkey", to_wstring(chord ? chord : defaultChord));
    else
        db.exec("INSERT INTO ranking(id,chord) VALUES(?,?) ON CONFLICT(id) "
                "DO UPDATE SET chord=excluded.chord",
                {recordId, to_wstring(chord)});
    back();
    refresh();
}
void AppCore::learn(const Item& item) {
    auto& r = ranking[item.id];
    ++r.count;
    r.last = time(nullptr);
    db.exec("INSERT INTO ranking(id,uses,last) VALUES(?,1,?) ON CONFLICT(id) "
            "DO UPDATE SET uses=uses+1,last=excluded.last",
            {item.id, to_wstring(r.last)});
}
void AppCore::favorite(const Item& item) {
    if (screen == Screen::Clipboard) {
        history.db.exec("UPDATE clips SET pin=1-pin WHERE rowid=?", {item.id});
    } else {
        int next = 0;
        if (!rank(item.id).favorite) {
            for (auto& r : ranking) next = std::max(next, r.second.favorite);
            ++next;
        }
        db.exec("INSERT INTO ranking(id,fav) VALUES(?,?) ON CONFLICT(id) "
                "DO UPDATE SET fav=excluded.fav",
                {item.id, to_wstring(next)});
    }
    refresh();
}
void AppCore::dialog(Str title, Str initial, std::function<void(Str)> done, bool confirmAction, bool secret) {
    prompt = std::move(title);
    submit = std::move(done);
    secretField = secret;
    navigate(confirmAction ? Screen::Confirm : Screen::Prompt, initial);
    SendMessageW(edit, EM_SETSEL, 0, -1);
    draw();
}
void AppCore::confirm(Str question, std::function<void()> done) {
    dialog(
        std::move(question), {}, [fn = std::move(done)](Str) { fn(); }, true);
}
void AppCore::menu(bool app) {
    if (action >= 0) {
        back();
        return;
    }
    if (collapsed()) {
        forceExpanded = true;
        resize();
        draw();
    }
    actions.clear();
    appMenu = app;
    menuQuery.clear();
    auto add = [&](Str title, Str combo, int icon, std::function<void()> runAction) {
        actions.push_back({title, combo, icon, std::move(runAction)});
    };
    if (app) {
        add(L"Tinycast Settings", L"Ctrl+,", 0xe713, [this] { navigate(Screen::Settings); });
        if (capture) add(L"Clipboard History", L"", 0xe77f, [this] { run(L"clipboard-history"); });
        if (available(L"search-emoji"))
            add(L"Emoji & Symbols", L"", 0xe76e, [this] { run(L"search-emoji"); });
        if (available(L"show-notes")) add(L"Show Notes", L"", 0xe70b, [this] { run(L"show-notes"); });
        if (available(L"my-schedule")) add(L"My Schedule", L"", 0xe787, [this] { run(L"my-schedule"); });
        add(L"About Tinycast", L"", 0xe946, [this] { command(L"about"); });
        add(L"Quit Tinycast", L"", 0xe7e8, [this] { command(L"quit"); });
    } else if (widget >= 0 && widget < int(cards.size()) && hasWidgets()) {
        add(L"Open Widget", L"Enter", 0xe751, [this] { activateCard(widget); });
        auto swapCard = [this](int direction) {
            int next = widget + direction;
            if (next < 0 || next >= int(cards.size())) return;
            std::swap(cards[widget], cards[next]);
            widget = next;
            Str order;
            for (auto& id : cards) order += (order.empty() ? L"" : L",") + id;
            db.set(L"cards", order);
            mirrorChanged();
            queueSync();
            draw();
        };
        if (widget > 0) add(L"Move Left", L"", 0xe72b, [swapCard] { swapCard(-1); });
        if (widget + 1 < int(cards.size())) add(L"Move Right", L"", 0xe72a, [swapCard] { swapCard(1); });
        add(L"Manage Widgets", L"", 0xe80a, [this] { navigate(Screen::Widgets); });
    } else {
        if (current()) {
            Item item = *current();
            Kind k = item.kind;
            add(primary(), L"Enter", 0xe751, [this, item] { perform(item); });
            if (k == Kind::File)
                add(looking ? L"Close Preview" : L"Quick Look", L"Space", 0xe890, [this] {
                    if (looking)
                        closeLook();
                    else
                        startLook();
                });
            if (k == Kind::App) {
                auto live = appWindows(item);
                if (!live.empty() && primary() != L"Switch to Application")
                    add(L"Switch to Application", L"", 0xe8a7,
                        [this, item] { appAction(item, AppAction::Switch); });
                add(L"New Window", L"Ctrl+Shift+N", 0xe78b,
                    [this, item] { appAction(item, AppAction::New); });
                if (item.canElevate())
                    add(L"Run as Administrator", L"", 0xea18,
                        [this, item] { appAction(item, AppAction::Admin); });
                if (!live.empty()) {
                    add(L"Restart Application", L"", 0xe72c,
                        [this, item] { appAction(item, AppAction::Restart); });
                    add(L"Quit Application", L"", 0xe8bb, [this, item] { appAction(item, AppAction::Quit); });
                    if (available(L"force-quit"))
                        add(L"Force Quit", L"", 0xe8bb,
                            [this, exe = fs::path(live.front().path).filename().wstring()] {
                                navigate(Screen::ForceQuit, exe);
                            });
                }
            }
            if (screen == Screen::Clipboard || k == Kind::Emoji || k == Kind::Snippet || k == Kind::Note ||
                k == Kind::Link || item.isPath() || k == Kind::App || k == Kind::Event)
                add(item.isPath()                            ? L"Copy Path"
                    : k == Kind::Link && !item.value.empty() ? L"Copy Link"
                                                             : L"Copy to Clipboard",
                    L"Ctrl+Enter", 0xe8c8, [this, item] { perform(item, true); });
            if (k == Kind::Fallback &&
                (item.id == L"web" || item.id == L"open" || item.id.rfind(L"web:", 0) == 0))
                add(L"Copy Link", L"Ctrl+Enter", 0xe8c8, [this, item] { perform(item, true); });
            if (k == Kind::WebSearch && !item.value.empty())
                add(L"Copy Link", L"Ctrl+Enter", 0xe8c8, [this, item] { perform(item, true); });
            if (k == Kind::Event)
                add(L"Meeting Details", L"", 0xe946, [this, item] { meetingDetails(item); });
            if (k == Kind::Image)
                add(L"Copy Text from Image", L"", 0xe8c8, [this, item] { indexImage(item.id); });
            if (screen == Screen::Clipboard && k != Kind::Image)
                add(L"Paste as Plain Text", L"Ctrl+Shift+↵", 0xe77f,
                    [this, item] { perform(item, false, true); });
            if ((screen == Screen::Home && k != Kind::RunningApp && k != Kind::Event &&
                 !item.isPath() && k != Kind::Fallback &&
                 k != Kind::Timer && k != Kind::Calculation && k != Kind::Color) ||
                screen == Screen::Emoji || screen == Screen::Clipboard) {
                bool pinned = screen == Screen::Clipboard ? item.value == L"1" : rank(item.id).favorite != 0;
                add(pinned ? L"Unpin" : L"Pin to Favorites", L"Ctrl+P", 0xe718,
                    [this, item] { favorite(item); });
                if (screen == Screen::Home) {
                    add(L"Assign Shortcut", L"", 0xe765, [this, item] { record(item.id); });
                    add(L"Set Alias", L"", 0xe70f, [this, item] {
                        dialog(L"Search alias for " + item.title, rank(item.id).alias, [this, item](Str s) {
                            db.exec("INSERT INTO ranking(id,alias) VALUES(?,?) ON CONFLICT(id) "
                                    "DO UPDATE SET alias=excluded.alias",
                                    {item.id, trim(s)});
                            refresh();
                        });
                    });
                    add(L"Hide from Search", L"", 0xe890, [this, item] {
                        db.exec("INSERT INTO ranking(id,hidden) VALUES(?,1) ON CONFLICT(id) "
                                "DO UPDATE SET hidden=1",
                                {item.id});
                        refresh();
                    });
                    add(L"Copy Deeplink", L"", 0xe71b, [this, item] {
                        writeClipboard(L"tinycast://command/" + encode(item.id));
                        hide();
                    });
                }
            }
            if (item.isPath() || (k == Kind::App && item.value.find(L":\\") == 1))
                add(L"Show in File Explorer", L"Ctrl+Shift+↵", 0xe8b7,
                    [this, item] { showInExplorer(item); });
            if (k == Kind::App)
                add(L"Uninstall Applications", L"", 0xe74d, [this] {
                    hide();
                    launch(L"ms-settings:appsfeatures");
                });
            if (k == Kind::Snippet) {
                add(L"Set Expansion Keyword", L"", 0xe943, [this, item] {
                    auto word = db.scalar("SELECT word FROM triggers WHERE id=?", {item.id});
                    dialog(L"Use a prefix such as !sig or ;addr. Leave blank to remove it.", word,
                           [this, item](Str value) {
                               auto trigger = trim(value);
                               if (trigger.empty())
                                   db.exec("DELETE FROM triggers WHERE id=?", {item.id});
                               else if (trigger.size() < 2 || trigger.size() > 32 ||
                                        iswalnum(trigger.front()) ||
                                        trigger.find_first_of(L" \t\r\n") != Str::npos ||
                                        !db.exec("INSERT INTO triggers VALUES(?,?) ON CONFLICT(id) DO UPDATE "
                                                 "SET word=excluded.word",
                                                 {item.id, trigger})) {
                                   report(L"Use a unique, punctuation-prefixed keyword (2–32 characters)");
                                   return;
                               }
                               configureExpansion();
                               report(!trigger.empty() && !enabled(L"expansion", false)
                                          ? L"Saved. Enable expansion in Privacy settings."
                                          : L"Keyword updated");
                           });
                });
            }
            if (k == Kind::Note && screen == Screen::Notes)
                add(L"Move to Trash", L"Ctrl+Del", 0xe74d, [this, item] { moveNote(item, false); });
            if ((k == Kind::Note && screen == Screen::Notes) || k == Kind::Snippet || k == Kind::Link ||
                k == Kind::Script || k == Kind::QuickAction)
                add(L"Rename", L"", 0xe70f, [this, item] { renameItem(item); });
            if (k == Kind::Text) {
                auto convert = [&](Str label, Conversion mode) {
                    add(label, L"", 0xe8d2, [this, id = item.id, mode] { transformClip(id, mode); });
                };
                convert(L"Paste as Uppercase", Conversion::Upper);
                convert(L"Paste as Lowercase", Conversion::Lower);
                convert(L"Paste as Title Case", Conversion::Title);
                convert(L"Clean Up Whitespace and Paste", Conversion::Clean);
                convert(L"Extract Links and Paste", Conversion::Links);
                if (available(L"create-snippet"))
                    add(L"Save as Snippet", L"", 0xe943,
                        [this, id = item.id] { author(Kind::Snippet, {}, {}, history.full(id)); });
            }
            if (k == Kind::Text)
                add(L"Edit Entry", L"Ctrl+E", 0xe70f,
                    [this, item] { author(Kind::Text, item.id, L"Clipboard Entry", history.full(item.id)); });
            if (k == Kind::Snippet || k == Kind::Link || k == Kind::Script || k == Kind::QuickAction ||
                (k == Kind::Event && item.id.rfind(L"ics:", 0) != 0))
                add(L"Edit", L"Ctrl+E", 0xe70f, [this, item] {
                    author(item.kind, item.id, item.title,
                           db.scalar("SELECT body FROM items WHERE id=?", {item.id}));
                });
            if (k == Kind::Snippet || k == Kind::Link || k == Kind::Script || k == Kind::QuickAction ||
                (k == Kind::Event && item.id.rfind(L"ics:", 0) != 0) || k == Kind::Room ||
                k == Kind::Layout || k == Kind::History || k == Kind::Chat || screen == Screen::Clipboard)
                add(L"Delete", L"Ctrl+Del", 0xe74d, [this, item] {
                    confirm(L"Delete “" + item.title.substr(0, 100) + L"”?", [this, item] {
                        if (screen == Screen::Clipboard)
                            history.db.exec("DELETE FROM clips WHERE rowid=?", {item.id});
                        else if (item.kind == Kind::History)
                            db.exec("DELETE FROM calculations WHERE input=?", {item.id});
                        else if (item.kind == Kind::Chat)
                            db.exec("DELETE FROM messages WHERE chat=?", {item.id});
                        else {
                            db.exec("DELETE FROM items WHERE id=?", {item.id});
                            db.exec("DELETE FROM ranking WHERE id=?", {item.id});
                            if (item.kind == Kind::Event) calendarTick(time(nullptr));
                        }
                        refresh();
                    });
                });
        }
        if (screen == Screen::Home && current() && rank(current()->id).favorite) {
            add(L"Move Favorite Up", L"Ctrl+Shift+↑", 0xe74a, [this] { reorder(-1); });
            add(L"Move Favorite Down", L"Ctrl+Shift+↓", 0xe74b, [this] { reorder(1); });
        }
        if (screen == Screen::Notes)
            add(L"Recently Deleted", L"", 0xe74d, [this] { navigate(Screen::Trash); });
        if (screen == Screen::Calc ||
            (screen == Screen::Home && current() && current()->kind == Kind::Calculation)) {
            if (current() && current()->kind == Kind::Calculation && current()->id == L"currency") {
                auto answer = current()->value + L" " + current()->detail;
                add(L"Copy with Currency", L"", 0xe8c8, [this, answer] {
                    if (writeClipboard(answer)) hide();
                    else report(L"Clipboard is busy");
                });
                add(L"Reverse Conversion", L"", 0xe8ab, [this, answer, from = current()->keywords] {
                    setQuery(answer + L" to " + from);
                    changed();
                });
                add(L"Refresh Exchange Rates", L"", 0xe72c, [this] { requestRates(); });
            }
            if (current())
                add(L"Use Answer", L"Ctrl+Enter", 0xe8ef,
                    [this] { handleKey(VK_RETURN, true, false, false); });
            add(L"Clear Calculator History", L"", 0xe74d, [this] {
                confirm(L"Clear all calculator history?", [this] {
                    db.exec("DELETE FROM calculations");
                    refresh();
                });
            });
        }
        if (screen == Screen::Clipboard)
            add(L"Clear Unpinned Entries", L"", 0xe74d, [this] {
                confirm(L"Clear all unpinned entries?", [this] {
                    history.db.exec("DELETE FROM clips WHERE pin=0");
                    refresh();
                });
            });
        if (screen == Screen::Chat && reply && !reply->cancelled && chat == activeChat)
            add(L"Stop Response", L"", 0xe71a, [this] { cancelReply(); });
        if (screen == Screen::Chat) add(L"New Conversation", L"", 0xe710, [this] { command(L"ai-chat"); });
        if (screen == Screen::Chat && !aiResponse.empty() && !reply &&
            !db.scalar("SELECT 1 FROM messages WHERE chat=? AND role='assistant' AND body=? LIMIT 1",
                       {chat, aiResponse})
                 .empty())
            add(L"Paste Response", L"", 0xe77f, [this] {
                if (writeClipboard(aiResponse)) paste();
            });
        if (screen == Screen::Chat && !aiResponse.empty())
            add(L"Copy Response", L"Ctrl+Enter", 0xe8c8, [this] {
                writeClipboard(aiResponse);
                hide();
            });
        if (screen == Screen::Chat) add(L"Chat History", L"", 0xe8bd, [this] { navigate(Screen::Chats); });
        if (screen == Screen::Notes || screen == Screen::Schedule || screen == Screen::Snippets ||
            screen == Screen::Links || screen == Screen::Scripts)
            add(L"Create New", L"Ctrl+N", 0xe710, [this] { handleKey('N', true, false, false); });
        if (screen == Screen::ForceQuit || inlineQuit)
            add(L"Refresh List", L"F5", 0xe72c, [this] { handleKey(VK_F5, false, false, false); });
        if (screen == Screen::Home && !recentSearches.empty()) {
            add(L"Previous Search", L"Alt+↑", 0xe81c, [this] { recall(1); });
            add(L"Clear Recent Searches", L"", 0xe74d, [this] {
                recentSearches.clear();
                searchDraft.clear();
                historyPosition = -1;
            });
        }
        if (screen == Screen::Home && available(L"search-files"))
            add(L"Search Files", L"Ctrl+F", 0xe8b7, [this] { openFileSearch(); });
        add(L"Open Settings", L"Ctrl+,", 0xe713, [this] { navigate(Screen::Settings); });
    }
    allActions = actions;
    action = 0;
    actionTop = 0;
    muted = true;
    SetWindowTextW(edit, L"");
    muted = false;
    draw();
}
void AppCore::searchActions() {
    menuQuery = textOf(edit);
    actions.clear();
    for (const auto& a : allActions)
        if (menuQuery.empty() || fuzzy(lower(menuQuery), lower(a.title)) >= 0 ||
            fuzzy(lower(menuQuery), lower(tr(a.title))) >= 0)
            actions.push_back(a);
    action = actionTop = 0;
    draw();
}
void AppCore::closeActions() {
    if (screen == Screen::Extension) PostMessageW(hwnd, extFrameEvent, 0, 0);
    action = -1;
    actions.clear();
    allActions.clear();
    menuQuery.clear();
    setQuery(query);
}
void AppCore::choose(int index) {
    if (index < 0 || index >= int(actions.size())) return;
    auto fn = actions[index].run;
    closeActions();
    fn();
    draw();
}
bool AppCore::consumed(int vk, bool ctrl, bool alt, bool shift) {
    if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return false;
    if (screen == Screen::Record || screen == Screen::Confirm || screen == Screen::Welcome) return true;
    if (action >= 0)
        return vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_UP || vk == VK_DOWN || vk == VK_TAB ||
               (ctrl && vk == 'K');
    if (vk == VK_SPACE && current() && current()->kind == Kind::File && !alt && !shift) return true;
    if ((screen == Screen::ForceQuit || inlineQuit) && vk == VK_F5) return true;
    if (!options.empty()) return true;
    if (vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_TAB) return true;
    if (screen == Screen::Prompt) return ctrl && vk == 'A';
    if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT || (vk == VK_F4 && alt)) return true;
    if ((widget >= 0 || screen == Screen::Emoji || (screen == Screen::Extension && extensions.grid)) &&
        (vk == VK_LEFT || vk == VK_RIGHT))
        return true;
    if (vk == VK_BACK && !shift && query.empty() && screen != Screen::Home) return true;
    if (screen == Screen::Home && ctrl && !alt && !shift && vk == 'F') return true;
    if (ctrl && (vk == 'K' || vk == 'A' || vk == 'E' || vk == 'N' || vk == 'P' || vk == VK_OEM_COMMA ||
                 vk == VK_DELETE || vk == VK_HOME || vk == VK_END || (vk >= '0' && vk <= '9')))
        return true;
    return false;
}
void AppCore::handleKey(int vk, bool ctrl, bool alt, bool shift) {
    caret = true;
    if (screen == Screen::Welcome) {
        if (vk == VK_ESCAPE)
            setup(2);
        else if (vk == VK_RETURN || vk == VK_RIGHT)
            setup(1);
        else if (vk == VK_LEFT || vk == VK_BACK)
            setup(-1);
        else if (vk == VK_SPACE)
            setup(0);
        return;
    }
    if (action < 0 && looking && (vk == VK_SPACE || (vk == VK_ESCAPE && !ctrl))) {
        closeLook();
        draw();
        return;
    }
    if (action < 0 && vk == VK_SPACE && current() && current()->kind == Kind::File) {
        startLook(!ctrl);
        return;
    }
    if (vk == VK_ESCAPE || (alt && vk == VK_F4)) {
        if (ctrl || alt)
            hide();
        else if (action >= 0 && !menuQuery.empty())
            SetWindowTextW(edit, L"");
        else if (action >= 0 || screen == Screen::Prompt || screen == Screen::Confirm ||
                 screen == Screen::Record)
            back();
        else if (widget >= 0) {
            widget = -1;
            draw();
        } else if (!query.empty() || (forceExpanded && screen == Screen::Home)) {
            forceExpanded = false;
            setQuery(L"");
            changed();
        } else
            back();
        return;
    }
    if (screen == Screen::Record) {
        if (vk == VK_BACK) {
            bind(0);
            return;
        }
        int mod = (ctrl ? MOD_CONTROL : 0) | (alt ? MOD_ALT : 0) | (shift ? MOD_SHIFT : 0) |
                  ((GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) ? MOD_WIN : 0);
        if ((mod & ~MOD_SHIFT) || (vk >= VK_F1 && vk <= VK_F24)) bind((mod << 8) | vk);
        return;
    }
    if (action >= 0) {
        if (vk == VK_RETURN)
            choose(action);
        else if (ctrl && vk == 'K')
            back();
        else if (!actions.empty() && (vk == VK_UP || vk == VK_DOWN || vk == VK_TAB)) {
            int n = int(actions.size());
            action = (action + (vk == VK_UP || (vk == VK_TAB && shift) ? n - 1 : 1)) % n;
            actionTop = std::clamp(actionTop, std::max(0, action - 9), action);
            draw();
        }
        return;
    }
    if (!options.empty() && vk != VK_RETURN) {
        if (vk == VK_DOWN || vk == VK_UP || vk == VK_TAB) selectOption(vk == VK_UP || shift ? -1 : 1);
        return;
    }
    if (ctrl && vk == 'A') {
        SendMessageW(edit, EM_SETSEL, 0, -1);
        draw();
        return;
    }
    if (screen == Screen::Confirm || screen == Screen::Prompt) {
        if (screen == Screen::Confirm && (vk == VK_UP || vk == VK_DOWN)) {
            offset = std::clamp(offset + (vk == VK_UP ? -60.f : 60.f), 0.f,
                                std::max(0.f, content - listBottom() + listTop()));
            draw();
            return;
        }
        if (screen == Screen::Confirm && vk == VK_RETURN && !ctrl) {
            back();
            return;
        }
        if (vk == VK_RETURN && submit) {
            auto fn = std::move(submit);
            if (pendingTool && ctrl && shift) chatGrants.insert(activeChat + L":" + pendingTool->server);
            pendingTool.reset();
            extensions.pendingReply.clear();
            auto value = query;
            back();
            fn(value);
        }
        return;
    }
    if (vk == VK_BACK) {
        back();
        return;
    }
    if ((screen == Screen::ForceQuit || inlineQuit) && vk == VK_F5) {
        notice.clear();
        loadSource();
        filter();
        draw();
        return;
    }
    if (screen == Screen::Home && alt && !ctrl && (vk == VK_UP || vk == VK_DOWN)) {
        recall(vk == VK_UP ? 1 : -1);
        return;
    }
    if (ctrl && vk == 'F' && screen == Screen::Home) {
        openFileSearch();
        return;
    }
    if (ctrl && vk == VK_OEM_COMMA) {
        navigate(Screen::Settings);
        return;
    }
    if (ctrl && vk == 'K') {
        menu(false);
        return;
    }
    if (ctrl && shift && vk == 'N' && current() && current()->kind == Kind::App) {
        appAction(*current(), AppAction::New);
        return;
    }
    if (ctrl && vk == 'N') {
        author(screen == Screen::Links      ? Kind::Link
               : screen == Screen::Scripts  ? Kind::Script
               : screen == Screen::Snippets ? Kind::Snippet
               : screen == Screen::Schedule ? Kind::Event
                                            : Kind::Note);
        return;
    }
    if (ctrl && (vk == 'P' || vk == 'E' || vk == VK_DELETE) && current()) {
        menu(false);
        for (int i = 0; i < int(actions.size()); ++i)
            if (actions[i].shortcut == (vk == 'P' ? L"Ctrl+P" : vk == 'E' ? L"Ctrl+E" : L"Ctrl+Del")) {
                choose(i);
                return;
            }
        if (action >= 0) back();
        return;
    }
    if (ctrl && vk >= '0' && vk <= '9') {
        if (inlineQuit) return;
        int slot = (vk - '0' + 9) % 10;
        for (auto& r : rows) {
            if ((screen == Screen::Clipboard ? r.item.value == L"1" : rank(r.item.id).favorite != 0) &&
                !slot--) {
                perform(r.item);
                return;
            }
        }
        return;
    }
    if (vk == VK_TAB && ctrl && screen == Screen::Clipboard) {
        clipFilter = (clipFilter + (shift ? 4 : 1)) % 5;
        filter();
        draw();
        return;
    }
    if (vk == VK_TAB) {
        ring(shift);
        return;
    }
    if (widget < 0 && ctrl && shift && (vk == VK_UP || vk == VK_DOWN) && screen == Screen::Home) {
        reorder(vk == VK_UP ? -1 : 1);
        return;
    }
    if (hasWidgets() && widget >= 0) {
        if (vk == VK_LEFT || vk == VK_RIGHT)
            widget = std::clamp(widget + (vk == VK_LEFT ? -1 : 1), 0, int(cards.size()) - 1);
        if (vk == VK_DOWN) {
            widget = -1;
            forceExpanded = true;
            resize();
        }
        if (vk == VK_RETURN) {
            activateCard(widget);
            return;
        }
        draw();
        return;
    }
    if (hasWidgets() && !selected && vk == VK_UP) {
        widget = 0;
        draw();
        return;
    }
    if (collapsed() && (vk == VK_DOWN || vk == VK_UP || vk == VK_RETURN)) {
        forceExpanded = true;
        resize();
        draw();
        return;
    }
    if (((ctrl && splitView()) || looking) &&
        (vk == VK_PRIOR || vk == VK_NEXT || vk == VK_HOME || vk == VK_END)) {
        if (vk == VK_HOME || vk == VK_END)
            previewScroll = vk == VK_HOME ? 0.f : previewMax;
        else
            previewScroll = std::clamp(previewScroll + (vk == VK_NEXT ? 230.f : -230.f), 0.f, previewMax);
        draw();
        return;
    }
    if (vk == VK_RETURN && ctrl && current() &&
        (current()->kind == Kind::Calculation || current()->kind == Kind::History)) {
        auto answer = current()->value;
        db.exec("INSERT OR REPLACE INTO calculations VALUES(?,?)", {current()->title, answer});
        if (screen != Screen::Home)
            navigate(Screen::Home, answer);
        else {
            setQuery(answer);
            changed();
        }
        return;
    }
    if (vk == VK_RETURN) {
        if (inlineQuit && !current()) {
            if (rows.empty())
                handleKey(VK_F5, false, false, false);
            else
                select(0);
            return;
        }
        if (pendingFiles && !current()) return;
        if (screen == Screen::Chat) {
            if (ctrl) {
                if (!aiResponse.empty()) writeClipboard(aiResponse);
            } else if (!trim(query).empty())
                ask(query);
        } else if (current())
            perform(*current(), ctrl && !shift, ctrl && shift);
        else
            back();
        return;
    }
    if (screen == Screen::Chat) {
        float end = std::max(0.f, content - 356);
        float page = vk == VK_PRIOR || vk == VK_NEXT ? 310.f : 60.f;
        if (ctrl && (vk == VK_HOME || vk == VK_END))
            offset = vk == VK_HOME ? 0.f : end;
        else
            offset = std::clamp(offset + ((vk == VK_UP || vk == VK_PRIOR) ? -page : page), 0.f, end);
        draw();
        return;
    }
    int n = int(rows.size());
    if (!n) return;
    int stride = screen == Screen::Emoji                          ? columns
                 : screen == Screen::Extension && extensions.grid ? extensions.grid
                                                                  : 1;
    int next = selected;
    if (vk == VK_UP) next -= stride;
    if (vk == VK_DOWN) next += stride;
    if (vk == VK_LEFT) --next;
    if (vk == VK_RIGHT) ++next;
    if (vk == VK_HOME) next = 0;
    if (vk == VK_END) next = n - 1;
    if (vk == VK_PRIOR) next = std::max(0, selected - 8 * stride);
    if (vk == VK_NEXT) next = std::min(n - 1, selected + 8 * stride);
    select(next < 0 ? n - 1 : next >= n ? 0 : next);
}
void AppCore::mouse(UINT msg, float x, float y) {
    if (msg == WM_LBUTTONUP) {
        if (anchor >= 0) ReleaseCapture();
        anchor = -1;
        return;
    }
    if (msg == WM_MOUSEMOVE && hover < 0) {
        TRACKMOUSEEVENT tracking{sizeof tracking, TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tracking);
    }
    if (msg == WM_MOUSEMOVE && anchor >= 0 && canvas) {
        SendMessageW(edit, EM_SETSEL, anchor, canvas->hitText(x));
        draw();
        return;
    }
    for (auto i = hits.rbegin(); i != hits.rend(); ++i) {
        if (!i->rect.contains(x, y)) continue;
        auto click = i->click;
        int index = i->index;
        if (msg == WM_MOUSEMOVE) {
            if (click != Click::Select && hover >= 0) {
                hover = -1;
                draw();
                return;
            }
            if (click == Click::Option && action != index) {
                action = index;
                draw();
            } else if (click == Click::Select && hover != index) {
                hover = index;
                draw();
            }
            return;
        }
        if (action >= 0 && click != Click::Option) {
            back();
            return;
        }
        switch (click) {
        case Click::Setup:
            setup(index);
            break;
        case Click::Filter:
            clipFilter = (clipFilter + 1) % 5;
            filter();
            draw();
            break;
        case Click::Select:
            widget = -1;
            select(index, false);
            if (msg == WM_RBUTTONUP)
                menu(false);
            else if (inlineQuit ? msg == WM_LBUTTONDOWN
                                : msg == WM_LBUTTONDBLCLK || screen == Screen::Settings ||
                                      screen == Screen::ExtensionManager)
                perform(*current());
            break;
        case Click::Option:
            choose(index);
            break;
        case Click::Back:
            back();
            break;
        case Click::Menu:
            menu(true);
            break;
        case Click::Actions:
            menu(false);
            break;
        case Click::Run:
            handleKey(VK_RETURN, screen == Screen::Confirm, false, false);
            break;
        case Click::Quick: {
            const Str ids[]{L"clipboard-history", L"search-emoji", L"search-files", L"search-quicklinks",
                            L"ai-chat"};
            if (index == 5)
                openFileSearch();
            else if (index == 4)
                handleKey(VK_TAB, false, false, false);
            else
                run(ids[index]);
            break;
        }
        case Click::Widget: {
            if (msg == WM_RBUTTONUP) {
                widget = index;
                menu(false);
            } else
                activateCard(index);
            break;
        }
        case Click::Field:
            SetFocus(edit);
            anchor = canvas->hitText(x);
            SetCapture(hwnd);
            SendMessageW(edit, EM_SETSEL, anchor, anchor);
            draw();
            break;
        }
        return;
    }
    if (msg == WM_MOUSEMOVE && hover >= 0) {
        hover = -1;
        draw();
    }
    if (msg != WM_MOUSEMOVE && action >= 0) back();
}
}
