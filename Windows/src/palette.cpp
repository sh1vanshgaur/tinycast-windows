#include "core.h"
#include <shellscalingapi.h>

namespace tc {
using Theme::blue;
using Theme::gold;
using Theme::green;
using Theme::orange;
using Theme::purple;
using Theme::shadow;
using Theme::splitWidth;
namespace {
void drawCurrency(Canvas& c, const CurrencyCard& card, Rect r, bool active, float alpha) {
    float middle = r.x + r.w * .5f;
    float y = r.y + r.h * .5f;
    c.rect(r, 8, c.ink, (active ? .082f : .045f) * alpha);
    c.line(middle, r.y, middle, y - 24, .12f * alpha);
    c.line(middle, y + 24, middle, r.y + r.h, .12f * alpha);
    c.symbol(0xe72a, {middle - 16, y - 20, 32, 22}, 14, .9f * alpha);
    c.text(card.caption, {middle - 118, y + 1, 236, 20}, 11.5f, .62f * alpha, 1, 1);

    auto width = [&](View text, float size) {
        auto layout = c.layout(text, size, 900, 42, 1, 1, false);
        DWRITE_TEXT_METRICS metrics{};
        return layout && SUCCEEDED(layout->GetMetrics(&metrics)) ? metrics.width : 0.f;
    };
    auto side = [&](const CurrencyLabel& label, float x) {
        float size = 25;
        float measured = width(label.amount, size);
        if (measured > 272) size = floorf(size * 272 / measured * 10) / 10;
        c.text(label.amount, {x - 138, y - 35, 276, 42}, size, .98f * alpha, 1, 1);
        float w = std::min(276.f, ceilf(width(label.name, 11.5f)) + 16);
        Rect badge{x - w / 2, y + 23, w, 21};
        c.rect(badge, 4, c.ink, .095f * alpha);
        c.text(label.name, badge, 11.5f, .88f * alpha, 1, 1);
    };
    side(card.from, middle - 220);
    side(card.to, middle + 220);
}
}
bool AppCore::hasWidgets() const {
    return widgets && !cards.empty() && screen == Screen::Home && query.empty();
}
bool AppCore::collapsed() const {
    return (compact && !forceExpanded && screen == Screen::Home && query.empty()) || screen == Screen::Record;
}
float AppCore::listTop() const { return hasWidgets() ? 126.f : 52.f; }
float AppCore::listBottom() const { return panelHeight - 52; }
Str AppCore::placeholder() const {
    switch (screen) {
    case Screen::Home:
        return L"Search for apps and commands…";
    case Screen::Clipboard:
        return L"Search clipboard history…";
    case Screen::Emoji:
        return L"Search emoji and symbols…";
    case Screen::Notes:
        return L"Search notes…";
    case Screen::Files:
        return L"Search files and folders…";
    case Screen::Settings:
        return L"Search settings…";
    case Screen::ExtensionManager:
        return L"Search extensions…";
    case Screen::ForceQuit:
        return L"Search running applications…";
    case Screen::Switch:
        return L"Switch windows…";
    case Screen::Menu:
        return L"Search menu items…";
    case Screen::Calc:
        return L"Search calculator history…";
    case Screen::Hidden:
        return L"Find hidden items…";
    case Screen::Snippets:
        return L"Search snippets…";
    case Screen::Links:
        return L"Search quicklinks…";
    case Screen::Scripts:
        return L"Search custom commands…";
    case Screen::Layouts:
        return L"Switch room or layout…";
    case Screen::Chat:
        return L"Ask Quick AI…";
    case Screen::Chats:
        return L"Search conversations…";
    case Screen::Shortcuts:
        return L"Search assigned shortcuts…";
    case Screen::Widgets:
        return L"Find a widget…";
    case Screen::Trash:
        return L"Search deleted notes…";
    case Screen::Extension:
        return extensions.title;
    case Screen::Languages:
        return L"Language";
    case Screen::Servers:
        return L"Search MCP servers…";
    case Screen::Welcome:
        return L"Welcome";
    case Screen::Dictionary:
        return L"Look up a word…";
    case Screen::Timers:
        return L"Search timers…";
    case Screen::Schedule:
        return L"Search events…";
    case Screen::Record:
        return L"Type a shortcut…";
    case Screen::Prompt:
        return L"Type a value…";
    case Screen::Confirm:
        return L"Confirm action";
    }
    return {};
}
Str AppCore::primary() const {
    if (widget >= 0 && hasWidgets()) return L"Open Widget";
    if (screen == Screen::Confirm) return L"Confirm";
    if (screen == Screen::Prompt) return L"Continue";
    if (screen == Screen::Chat) return L"Send";
    if (screen == Screen::Trash) return L"Restore Note";
    if (screen == Screen::Hidden) return L"Show in Search";
    if (inlineQuit && !current()) return rows.empty() ? L"Refresh List" : L"Select Application";
    if (!current()) return pendingFiles ? L"Searching…" : L"Back";
    switch (current()->kind) {
    case Kind::RunningApp:
        return L"Force Quit";
    case Kind::WebSearch:
        return current()->value.empty() ? L"Enter Search" : L"Open in Browser";
    case Kind::Utility:
        if (current()->id == L"uuid" || current()->id == L"epoch") return L"Copy Result";
        if (current()->value.empty()) return L"Enter Text";
        return L"Copy Result";
    case Kind::ExtensionRow: {
        auto entry = extensions.actions.find(current()->id);
        if (entry != extensions.actions.end() && !entry->second.empty()) return entry->second.front()[1];
        return extensions.form.count(current()->id) ? L"Edit" : L"Actions";
    }
    case Kind::Event:
        return current()->value.empty() ? L"Details" : L"Join Meeting";
    case Kind::Timer:
        return L"Start Timer";
    case Kind::Alarm:
        return L"Cancel Timer";
    case Kind::App:
        return current()->identity && running.count(current()->identity->path) ? L"Switch to Application"
                                                                               : L"Open Application";
    case Kind::Definition:
        return L"Copy Definition";
    case Kind::History:
    case Kind::Calculation:
    case Kind::Color:
        return L"Copy Result";
    case Kind::Snippet:
    case Kind::Text:
    case Kind::Image:
    case Kind::FileClip:
        return L"Paste";
    case Kind::Emoji:
        return L"Paste Emoji";
    case Kind::Folder:
        return L"Open Folder";
    case Kind::File:
        return L"Open File";
    case Kind::Fallback:
        return current()->title;
    case Kind::Note:
        return L"Open Note";
    case Kind::Link:
        return L"Open Quicklink";
    case Kind::Setting:
        return L"Open Setting";
    case Kind::Option:
        return L"Change";
    case Kind::Switch:
        return L"Switch Window";
    case Kind::System:
        return L"Run Action";
    case Kind::Layout:
        return L"Apply Layout";
    case Kind::Room:
        return L"Enter Room";
    default:
        return L"Run Command";
    }
}
void AppCore::layoutRows() {
    float y = 0;
    int col = 0;
    for (auto& row : rows) {
        if (!row.heading.empty()) {
            if (col) {
                y += 64;
                col = 0;
            }
            y += y ? 34.f : 21.f;
        }
        row.y = y;
        if (screen == Screen::Emoji || (screen == Screen::Extension && extensions.grid)) {
            row.col = col;
            row.height = 64;
            if (++col == (screen == Screen::Extension ? extensions.grid : columns)) {
                y += 64;
                col = 0;
            }
        } else {
            auto k = row.item.kind;
            row.height = k == Kind::Calculation && row.item.id == L"currency" ? 130.f
                         : k == Kind::Calculation || k == Kind::Color         ? 112.f
                         : k == Kind::RunningApp                              ? 50.f
                                                                              : Theme::row;
            y += row.height;
        }
    }
    content = y + (col ? 64 : 0);
}
void AppCore::resize(bool reposition) {
    if (!visible) return;
    float h = collapsed()                                               ? (hasWidgets() ? 128.f : 56.f)
              : (screen == Screen::Confirm && prompt.size() > 128)      ? Theme::height
              : (screen == Screen::Confirm || screen == Screen::Prompt) ? 202.f
                                                                        : Theme::height;
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR monitor = reposition ? MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST)
                                  : MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    Box work = area(monitor);
    UINT dx = 96, dy = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dx, &dy);
    auto userScale = float(std::clamp(integer(db.get(L"size"), 100), 80, 125)) / 100;
    float s =
        testing ? 1.5f : std::min({float(dx) / 96 * userScale, float(work.w) / 758, float(work.h) / 483});
    if (reposition) {
        originX = work.x + (work.w - int(750 * s)) / 2;
        originY = work.y + std::min(int(float(work.h) * .18f), work.h - int(475 * s));
    }
    if (!canvas || scale != s || h != panelHeight || light != canvas->light) {
        scale = s;
        panelHeight = h;
        canvas = std::make_unique<Canvas>();
        canvas->stripCache = &recentPanel;
        canvas->iconCache = &iconCache;
        canvas->factory = graphicsFactory;
        canvas->font = textFactory;
        if (!canvas->init(s, h, light)) {
            canvas.reset();
            return;
        }
        // Keep the factories across reopens, never the window-sized render targets.
        graphicsFactory = canvas->factory;
        textFactory = canvas->font;
    }
    if (canvas->transparency != transparency) {
        canvas->transparency = transparency;
        canvas->background.Reset();
    }
    canvas->highlight = highlight;
    if (!testing) {
        int margin = int(shadow * scale);
        SetWindowPos(hwnd, HWND_TOPMOST, originX - margin, originY - margin, canvas->width, canvas->height,
                     SWP_NOACTIVATE);
    }
}
void AppCore::drawHeader(Canvas& c) {
    bool home = screen == Screen::Home;
    c.symbol(home ? 0xe721 : 0xe72b, {13, 9, 29, 38}, 18, .63f);
    hits.push_back({{9, 8, 34, 38}, home ? Click::Field : Click::Back, 0});
    float width = 570;
    if (collapsed() && home && !hasWidgets()) {
        int i = 0;
        static const Str destinations[]{L"clipboard-history", L"search-emoji", L"search-files",
                                        L"search-quicklinks"};
        for (int glyph : {0xe77f, 0xe76e, 0xe8b7, 0xe71b}) {
            bool active = available(destinations[i]);
            float x = 596 + float(i) * 35;
            c.rect({x, 13, 30, 30}, 9, c.ink, .055f);
            c.symbol(glyph, {x, 13, 30, 30}, 15, active ? .75f : .22f);
            if (active) hits.push_back({{x, 13, 30, 30}, Click::Quick, i});
            ++i;
        }
        width = 534;
    } else if (home && fileTerm()) {
        c.text(tr(L"Search Files"), {584, 10, 96, 36}, 12, .64f, 1, 2);
        c.key(L"Ctrl", 688, 19.5f, 26);
        c.key(L"F", 718, 19.5f);
        hits.push_back({{584, 8, 154, 40}, Click::Quick, 5});
        width = 521;
    } else if (home && available(L"ai-chat")) {
        c.text(tr(L"Quick AI"), {620, 10, 81, 36}, 12, .62f, 1, 2);
        c.key(L"⇥", 708, 19.5f);
        hits.push_back({{632, 8, 104, 40}, Click::Quick, 4});
    } else {
        Str tail;
        if (screen == Screen::Clipboard) {
            static const Str filters[]{L"All Types", L"Text", L"Images", L"Files", L"Pinned"};
            tail = tr(filters[clipFilter]) + L"  ⌄";
            hits.push_back({{602, 10, 128, 36}, Click::Filter, 0});
        } else if (screen == Screen::Emoji)
            tail = L"Emoji & Symbols";
        else if (screen == Screen::Chat)
            tail = L"Quick AI";
        else if (screen == Screen::Record)
            tail = L"Backspace to clear";
        else if (screen == Screen::Settings)
            tail = L"Settings";
        else if (screen == Screen::ForceQuit)
            tail = L"Force Quit";
        else if (screen == Screen::Files)
            tail = pendingFiles ? L"Searching…" : L"Files";
        else if (screen == Screen::Confirm || screen == Screen::Prompt)
            tail = L"Tinycast";
        else if (!rows.empty())
            tail = to_wstring(rows.size()) + tr(rows.size() == 1 ? L" item" : L" items");
        c.text(tr(tail), {586, 10, 141, 36}, 12, .58f, 1, 2);
        width = 534;
    }
    if (query.empty()) c.text(tr(placeholder()), {53, 9, width, 37}, 20, .455f, 0);
    DWORD a = 0, b = 0;
    SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
    if (screen != Screen::Record && screen != Screen::Confirm) {
        Str visibleText = secretField ? Str(query.size(), L'•') : query;
        c.search(visibleText, 50, width, int(a), int(b), caret&& action < 0);
        hits.push_back({{45, 8, width + 5, 40}, Click::Field, 0});
    }
}
void AppCore::drawWidgets(Canvas& c) {
    for (int i = 0; i < int(cards.size()); ++i) {
        auto it =
            std::find_if(gallery().begin(), gallery().end(), [&](auto& c1) { return c1.id == cards[i]; });
        if (it == gallery().end()) continue;
        const auto& card = *it;
        float width = 736.f / float(cards.size());
        float x = 10 + float(i) * width;
        Rect r{x, 55, width - 6, 60};
        c.rect(r, 12, c.ink, widget == i ? .14f : .05f);
        c.rect(r, 12, widget == i ? card.tint : c.ink, widget == i ? .75f : .08f, .9f);
        c.symbol(card.icon, {x + 10, 65, 30, 40}, 18, .9f, card.tint);
        c.text(card.id == L"clock" ? when(L"%A, %d %B") : tr(card.title), {x + 46, 63, width - 62, 18}, 11,
               .55f);
        c.text(cardValues[card.id], {x + 46, 81, width - 62, 24}, 16);
        hits.push_back({r, Click::Widget, i});
    }
}
void AppCore::drawList(Canvas& c) {
    float top = listTop(), bottom = listBottom();
    float w = splitView() && !rows.empty() ? splitWidth : 750;
    if (rows.empty()) {
        auto fileSearch = fileTerm();
        Str message = screen == Screen::Timers && query.empty()       ? L"Try “timer 15m” in the launcher"
                      : screen == Screen::Dictionary && query.empty() ? L"Enter an English word"
                      : screen == Screen::Dictionary && definitionJob.valid() ? L"Looking up…"
                      : fileSearch && pendingFiles                            ? L"Searching…"
                      : fileSearch && fileSearch->empty()                     ? L"Type a file name"
                      : screen == Screen::Menu ? L"No standard menu in this window"
                      : screen == Screen::ForceQuit && query.empty() ? L"No applications to quit"
                      : query.empty()          ? L"No items yet"
                                               : L"No results";
        c.rect({w / 2 - 25, 166, 50, 50}, 14, c.ink, .055f);
        c.symbol(screen == Screen::Dictionary ? 0xe82d
                 : fileSearch                 ? 0xe8b7
                                              : 0xe721,
                 {0, 166, w, 50}, 24, .55f);
        c.text(tr(message), {8, 222, w - 16, 34}, 14, .58f, 1, 1);
        if (screen == Screen::Links || screen == Screen::Notes || screen == Screen::Snippets ||
            screen == Screen::Scripts || screen == Screen::Schedule)
            c.text(tr(L"Press Ctrl+N to create one"), {8, 254, w - 16, 26}, 12, .49f, 0, 1);
        return;
    }
    int favoriteSlot = 0;
    // Finish the fade in the gap above the floating controls.
    const float edge = bottom + 6;
    c.clip({6, top - 2, w - 12, edge - top + 2});
    for (int i = 0; i < int(rows.size()); ++i) {
        auto& row = rows[i];
        auto& item = row.item;
        bool showFavorite =
            screen == Screen::Home && query.empty() && rank(item.id).favorite > 0 && favoriteSlot < 10;
        if (showFavorite) ++favoriteSlot;
        float y = top + row.y - offset;
        if (y + row.height <= top) continue;
        if (y >= edge) break;
        float alpha = std::clamp((bottom + 8 - y) / row.height, 0.f, 1.f);
        if (offset > 0) alpha *= std::clamp((y + row.height - top) / row.height, 0.f, 1.f);
        if (!row.heading.empty()) c.text(tr(row.heading), {16, y - 22, w - 32, 20}, 11.5f, .58f * alpha);
        bool active = i == selected && widget < 0;
        auto k = item.kind;
        Rect r{8, y, w - 16, row.height};
        if (screen == Screen::Extension && extensions.grid) {
            float stride = 718.f / float(extensions.grid);
            r = {16 + float(row.col) * stride + 2, y + 2, stride - 4, 59};
            c.rect(r, 12, c.ink, (active ? .16f : i == hover ? .09f : .046f) * alpha);
            if (active) c.rect(r, 12, c.ink, .22f, 1);
            c.symbol(item.icon, {r.x + (r.w - 30) / 2, r.y + 3, 30, 29}, 20, alpha, item.tint);
            c.text(item.title, {r.x + 5, r.y + 28, r.w - 10, 26}, 13, .92f * alpha, 1, 1);
        } else if (screen == Screen::Emoji) {
            float stride = 718.f / float(columns);
            r = {16 + float(row.col) * stride + 2, y + 2, stride - 4, 59};
            c.rect(r, 12, c.ink, (active ? .16f : i == hover ? .09f : .046f) * alpha);
            if (active) c.rect(r, 12, c.ink, .21f, 1);
            auto icon = glyphs.cells.find(item.value);
            if (icon != glyphs.cells.end() && !icon->second.pixels.empty())
                c.image(icon->second, {r.x + (r.w - 42) / 2, r.y + (r.h - 42) / 2, 42, 42});
            else
                c.text(item.value, r, 31, .65f, 5, 1);
        } else if (k == Kind::RunningApp) {
            if (active || i == hover) c.rect(r, 10, c.ink, (active ? .10f : .045f) * alpha);
            if (active) c.rect({r.x + 2, y + 10, 2.5f, 30}, 1.25f, Theme::red, .92f * alpha);
            c.icon(item, 17, y + 13, alpha, false);
            float end = inlineQuit ? w - 138 : w;
            c.text(item.title, {52, y + 3, end - 188, 23}, 14, .96f * alpha, 1);
            c.text(item.detail, {52, y + 25, end - 188, 20}, 11.5f, .60f * alpha);
            c.text(L"PID " + item.id, {end - 128, y, 106, 50}, 12, .66f * alpha, 4, 2);
            if (inlineQuit) {
                Rect button{end - 6, y + 12, 124, 26};
                c.rect(button, 7, Theme::red, (active || i == hover ? .20f : .12f) * alpha);
                c.text(tr(L"Force Quit"), button, 12, alpha, 1, 1, light ? 0xa62e29 : 0xff918c);
            }
        } else if (k == Kind::Calculation && item.id == L"currency" && currencyCard) {
            r.h -= 6;
            drawCurrency(c, *currencyCard, r, active, alpha);
        } else if (k == Kind::Calculation || k == Kind::Color) {
            r.h -= 6;
            c.rect(r, 10, c.ink, active ? .075f : .045f);
            c.rect(r, 10, c.ink, .10f, .8f);
            if (k == Kind::Color) c.rect({28, y + 34, 36, 36}, 10, item.tint);
            c.text(item.title, {66, y + 13, 260, 49}, 23, .86f, 1, 1);
            c.symbol(0xe72a, {348, y + 30, 54, 40}, 21, .57f);
            c.text(item.value, {412, y + 13, 304, 49}, 23, .94f, 1, 1);
            for (int n = 0; n < 2; ++n) {
                bool longLabel = n && item.detail.size() > 12;
                Rect badge{longLabel ? 448.f : (n ? 517.f : 149.f), y + 65, longLabel ? 232.f : 94.f, 21};
                c.rect(badge, 7, c.ink, .07f);
                c.text(n                  ? item.detail
                       : k == Kind::Color ? (item.detail == L"Hex" ? L"RGB" : L"Hex")
                                          : L"Expression",
                       badge, 11, .65f, 1, 1);
            }
        } else {
            if (active || i == hover) c.rect(r, 10, c.ink, (active ? .102f : .045f) * alpha);
            if (active) c.rect({r.x + 2, y + 10, 2.5f, row.height - 20}, 1.25f, highlight, .92f * alpha);
            c.icon(item, 17, y + 7, alpha, splitView());
            if (k == Kind::App &&
                (running.count(item.name) || (item.identity && running.count(item.identity->path))))
                c.rect({27.5f, y + 32, 3, 3}, 1.5f, c.ink, .52f);
            bool limited = splitView();
            c.text(item.title, {52, y, limited ? w - 76 : w - 270, 38}, 13.5f, .875f * alpha);
            if (!limited) {
                auto chord = rank(item.id).chord;
                Str detail = chord && screen == Screen::Home ? keyName(chord) : item.detail;
                if (k == Kind::Alarm) {
                    c.rect({w - 116, y + 7, 96, 24}, 8, orange, .15f * alpha);
                    c.text(alarmRemaining(item.value), {w - 116, y, 96, 38}, 14, .96f * alpha, 4, 1);
                } else if (item.isPath()) {
                    c.text(item.detail, {w - 226, y, 209, 38}, 12, .59f * alpha, 1, 2, 0, false, true);
                } else if (k == Kind::Link && !item.value.empty()) {
                    c.rect({w - 227, y + 7, 208, 24}, 8, highlight, .135f * alpha);
                    c.text(item.value, {w - 218, y, 190, 38}, 12, .89f * alpha, 1, 1);
                } else if (k == Kind::Fallback && item.id == L"file") {
                    c.text(detail, {w - 226, y, 145, 38}, 12, .59f * alpha, 1, 2);
                    c.key(L"Ctrl", w - 72, y + 10.5f, 32);
                    c.key(L"F", w - 35, y + 10.5f);
                } else if (k == Kind::Option && (detail == L"On" || detail == L"Off")) {
                    bool on = detail == L"On";
                    c.rect({694, y + 9, 36, 20}, 10, on ? highlight : c.ink, on ? .97f : .2f);
                    c.rect({on ? 712.f : 696.f, y + 11, 16, 16}, 8, 0xffffff, .98f);
                } else if (showFavorite && !chord && y >= top && y + row.height <= bottom) {
                    c.text(tr(detail), {w - 226, y, 145, 38}, 12, .59f * alpha, 1, 2);
                    c.key(L"Ctrl", w - 72, y + 10.5f, 32);
                    c.key(to_wstring(favoriteSlot % 10), w - 35, y + 10.5f);
                } else
                    c.text(tr(detail), {w - 226, y, 209, 38}, 12, .59f * alpha, 1, 2);
            } else if (screen == Screen::Clipboard && item.value == L"1")
                c.symbol(0xe718, {w - 28, y, 16, 38}, 11, .55f);
        }
        float hitTop = std::max(r.y, top);
        float hitBottom = std::min(r.y + r.h, bottom);
        if (hitBottom > hitTop) hits.push_back({{r.x, hitTop, r.w, hitBottom - hitTop}, Click::Select, i});
    }
    c.fade(bottom - 15, edge);
    c.pop();
    if (offset > 0) c.scrollbar(w - 6, top, bottom - top, content, offset);
}
void AppCore::drawPreview(Canvas& c) {
    if (!current()) return;
    c.line(296, 61, 296, 409, .1f);
    auto accent =
        screen == Screen::Extension && current()->detail.size() == 7 && current()->detail.front() == L'#'
            ? color(current()->detail)
            : std::optional<unsigned>{};
    if (accent) {
        c.rect({318, 74, 406, 186}, 16, *accent);
        c.rect({318, 74, 406, 186}, 16, c.ink, .1f, 1);
        c.text(current()->title, {318, 270, 406, 42}, 22, .97f, 1);
        c.text(current()->detail, {318, 311, 406, 30}, 15, .68f, 4);
        return;
    }
    if (!bitmap.pixels.empty())
        c.image(bitmap, {316, 76, 410, 270});
    else {
        bool full = screen == Screen::Extension && current()->detail.empty();
        float frame = full ? 330.f : 264.f;
        c.measure(previewBlock, preview, 402, screen == Screen::Scripts ? 4 : 0);
        previewMax = std::max(0.f, previewBlock.height - frame);
        previewScroll = std::clamp(previewScroll, 0.f, previewMax);
        c.clip({316, 74, 410, frame});
        c.paragraph(previewBlock, 318, 74 - previewScroll);
        c.pop();
        c.scrollbar(736, 74, frame, previewBlock.height, previewScroll);
        if (full) return;
    }
    c.line(316, 357, 727, 357, .09f);
    c.text(screen == Screen::Dictionary  ? L"WordNet 3.0"
           : screen == Screen::Extension ? tr(L"Details")
                                         : tr(L"Type"),
           {318, 366, 100, 32}, 12, .55f);
    c.text(tr(current()->detail), {424, 366, 298, 32}, 12, .84f, 1, 2);
}
void AppCore::drawChat(Canvas& c) {
    constexpr float top = 60, viewport = 356, left = 62, textWidth = 650, messageGap = 46;
    if (transcript.empty() && aiResponse.empty()) {
        c.rect({346, 158, 58, 58}, 16, purple, .12f);
        c.symbol(0xe945, {346, 158, 58, 58}, 26, 1, purple);
        c.text(tr(L"Quick AI"), {30, 227, 690, 32}, 22, .95f, 1, 1);
        c.text(tr(L"Ask a question to start a conversation."), {30, 264, 690, 28}, 14, .68f, 0, 1);
        offset = content = 0;
        return;
    }
    bool follow = offset >= content - viewport - 1;
    content = 14;
    for (auto& line : transcript) {
        c.measure(line.block, line.body, textWidth);
        content += messageGap + line.block.height;
    }
    if (!aiResponse.empty()) {
        c.measure(lastAnswer, aiResponse, textWidth);
        content += messageGap + lastAnswer.height;
    }
    float end = std::max(0.f, content - viewport);
    offset = follow ? end : std::clamp(offset, 0.f, end);
    float y = top + 8 - offset;
    c.clip({12, top, 718, viewport});
    auto showLine = [&](bool user, const Paragraph& block) {
        if (y < top + viewport && y + block.height + 30 > top) {
            auto tint = user ? blue : purple;
            c.rect({22, y + 1, 28, 28}, 9, tint, .14f);
            c.symbol(user ? 0xe77b : 0xe945, {22, y + 1, 28, 28}, 15, 1, tint);
            c.text(tr(user ? L"You" : L"Assistant"), {left, y, 400, 20}, 12, .65f);
            c.paragraph(block, left, y + 23);
        }
        y += messageGap + block.height;
    };
    for (auto& line : transcript) showLine(line.user, line.block);
    if (!aiResponse.empty()) showLine(false, lastAnswer);
    c.pop();
    c.scrollbar(739, top, viewport, content, offset);
}
void AppCore::drawFooter(Canvas& c) {
    float y = panelHeight - 44;
    auto pill = [&](Rect r) {
        c.rect({r.x, r.y + 2, r.w, r.h}, 18, 0, .2f);
        c.ramp(r, 18, light ? 0xffffff : 0x424244, light ? 0xe8e8ec : 0x313134, .97f);
        c.rect(r, 18, c.ink, .15f, .85f);
    };
    bool dialog = screen == Screen::Prompt || screen == Screen::Confirm;
    if (!dialog) {
        Rect left{8, y, 36, 36};
        pill(left);
        c.line(19, y + 16, 33, y + 16, .65f, 1.65f);
        c.line(19, y + 21, 27, y + 21, .65f, 1.65f);
        hits.push_back({left, Click::Menu, 0});
    } else {
        c.symbol(secretField                 ? 0xe72e
                 : screen == Screen::Confirm ? 0xe946
                                             : 0xe70f,
                 {10, y, 32, 36}, 15, .58f);
    }
    auto primaryText = tr(primary()), actionsText = tr(L"Actions");
    auto extent = [&](const Str& text, float minWidth, float maxWidth) {
        auto layout = c.layout(text, 12, 500, 36, 1, 0, false);
        DWRITE_TEXT_METRICS metrics{};
        if (!layout || FAILED(layout->GetMetrics(&metrics))) return minWidth;
        return std::clamp(ceilf(metrics.width) + 16, minWidth, maxWidth);
    };
    float split = dialog ? 742.f : 742.f - 72 - extent(actionsText, 63, 105);
    float keysWidth = screen == Screen::Confirm ? 51.f : 33.f;
    float labelWidth = extent(primaryText, dialog ? 95.f : 107.f, dialog ? 188.f : 162.f);
    Rect right{split - labelWidth - keysWidth, y, 742 - split + labelWidth + keysWidth, 36};
    if (!notice.empty())
        c.text(notice, {56, y, right.x - (screen == Screen::Confirm ? 196 : 66), 36}, 12, .92f);
    else if (inlineQuit && !rows.empty()) {
        c.symbol(0xe7ba, {50, y, 24, 36}, 14, .92f, light ? 0xa62e29 : Theme::red);
        c.text(tr(L"Unsaved work will be lost."), {80, y, right.x - 90, 36}, 12, .8f);
    } else if (screen == Screen::ForceQuit || inlineQuit) {
        c.key(L"F5", 56, y + 9.5f, 28);
        c.text(tr(L"Refresh List"), {92, y, right.x - 102, 36}, 12, .7f);
    } else if (current() && current()->kind == Kind::File) {
        c.key(tr(L"Space"), 56, y + 9.5f, 65);
        c.text(tr(looking ? L"Close Preview" : L"Quick Look"), {130, y, right.x - 140, 36}, 12, .7f);
    } else if (screen == Screen::Home && current() && current()->isPath()) {
        c.key(L"Ctrl", 56, y + 9.5f, 32);
        c.key(L"↵", 93, y + 9.5f);
        c.text(tr(L"Copy Path"), {120, y, right.x - 130, 36}, 12, .7f);
    } else if (screen == Screen::Home && current() && current()->kind == Kind::Link &&
               linkArguments.count(current()->id)) {
        const auto& item = *current();
        auto& alias = rank(item.id).alias;
        auto hint = alias.empty() ? item.title : alias;
        c.text(hint + L"  ‹" + tr(linkArguments.at(item.id)) + L"›", {56, y, right.x - 66, 36}, 12, .7f);
    } else if (screen == Screen::Emoji && current())
        c.text(current()->title, {56, y, right.x - 66, 36}, 12, .7f);
    else if (splitView() && current())
        c.text(current()->title, {56, y, right.x - 66, 36}, 12, .6f);
    pill(right);
    c.text(primaryText, {right.x + 4, y, labelWidth, 36}, 12, .96f, 1, 1);
    if (screen == Screen::Confirm) {
        c.text(L"Ctrl ↵", {split - keysWidth, y, keysWidth - 5, 36}, 11, .7f, 1, 1);
        Rect cancel{right.x - 130, y, 120, 36};
        c.text(tr(L"Cancel") + L"    ↵", cancel, 12, .9f, 1, 1);
        hits.push_back({cancel, Click::Back, 0});
    } else
        c.key(L"↵", split - 29, y + 9.5f);
    hits.push_back({{right.x, y, split - right.x, 36}, Click::Run, 0});
    if (dialog) return;
    c.line(split, y + 10, split, y + 26, .14f);
    c.text(actionsText, {split + 3, y, 670 - split, 36}, 12, .66f, 1, 1);
    c.key(L"Ctrl", 676, y + 9.5f, 32);
    c.key(L"K", 713, y + 9.5f);
    hits.push_back({{split, y, 742 - split, 36}, Click::Actions, 0});
}
void AppCore::drawMenu(Canvas& c) {
    actionTop = std::clamp(actionTop, std::max(0, action - 9), action);
    float h = 48 + float(std::clamp(int(actions.size()), 1, 10)) * 34;
    float x = appMenu ? 8.f : 422.f;
    float y = panelHeight - h - 51;
    for (int i = 10; i > 0; --i) {
        float d = float(i);
        c.rect({x - d, y - d + 4, 320 + 2 * d, h + 2 * d}, 16 + d, 0, .035f);
    }
    c.ramp({x, y, 320, h}, 16, light ? 0xffffff : 0x333336, light ? 0xf0f0f3 : 0x252527);
    c.rect({x, y, 320, h}, 16, c.ink, .16f, 1);
    c.symbol(0xe721, {x + 12, y + 4, 24, 32}, 14, .6f);
    c.text(menuQuery.empty() ? tr(L"Search actions…") : menuQuery, {x + 43, y + 4, 264, 32}, 14,
           menuQuery.empty() ? .55f : 1.f);
    c.line(x + 12, y + 39, x + 308, y + 39, .1f);
    if (actions.size() > 10) {
        float thumb = 3400.f / float(actions.size());
        c.rect({x + 314, y + 42 + float(actionTop) * 34.f * 10.f / float(actions.size()), 2, thumb}, 1, c.ink,
               .34f);
    }
    if (actions.empty()) c.text(tr(L"No matching actions"), {x + 16, y + 42, 288, 32}, 13, .6f);
    for (int i = actionTop; i < std::min(actionTop + 10, int(actions.size())); ++i) {
        auto& a = actions[i];
        Rect r{x + 6, y + 42 + float(i - actionTop) * 34, 308, 34};
        if (i == action) c.rect(r, 10, highlight, .185f);
        c.symbol(a.icon, {x + 13, r.y, 22, 34}, 14, .76f);
        c.text(tr(a.title), {x + 43, r.y, 195, 34}, 13, .92f);
        c.text(a.shortcut, {x + 230, r.y, 74, 34}, 11, .6f, 1, 2);
        hits.push_back({r, Click::Option, i});
    }
}
void AppCore::draw() {
    if (!visible || !canvas) return;
    auto& c = *canvas;
    hits.clear();
    if (screen == Screen::Emoji) prepareGlyphs();
    c.begin(panelHeight);
    if (screen == Screen::Welcome) {
        drawSetup(c);
        c.finish(hwnd, !testing);
        return;
    }
    drawHeader(c);
    if (hasWidgets()) drawWidgets(c);
    if (!collapsed()) {
        if (screen == Screen::Confirm || screen == Screen::Prompt) {
            if (!options.empty())
                c.text(L"↑ ↓   " + to_wstring(choice + 1) + L" of " + to_wstring(options.size()),
                       {21, 120, 706, 26}, 13, .58f);
            if (screen == Screen::Confirm && panelHeight == Theme::height) {
                auto layout = c.layout(prompt, 15, 700, 200000, 0, 0, true);
                DWRITE_TEXT_METRICS metrics{};
                if (layout && SUCCEEDED(layout->GetMetrics(&metrics))) {
                    content = metrics.height + 30;
                    c.clip({21, 60, 707, 348});
                    c.brush->SetColor(D2D1::ColorF(c.ink, .9f));
                    c.target->DrawTextLayout({21, 64 - offset}, layout.Get(), c.brush.Get());
                    c.pop();
                    if (content > listBottom() - listTop())
                        c.text(L"↑ ↓", {426, panelHeight - 43, 38, 29}, 12, .7f);
                }
            } else
                c.text(tr(prompt), {21, 63, 707, options.empty() ? 78.f : 50.f}, 15, .82f, 0, 0, 0, true);
        } else if (looking) {
            drawLook(c);
        } else if (screen == Screen::Chat) {
            drawChat(c);
        } else {
            drawList(c);
            if (splitView()) drawPreview(c);
        }
        drawFooter(c);
        if (action >= 0) drawMenu(c);
    }
    c.finish(hwnd, !testing);
    requestIcons();
}
}
