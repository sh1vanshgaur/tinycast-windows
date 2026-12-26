#include "core.h"
#include <set>

namespace tc {
namespace {
std::vector<HMONITOR> monitors() {
    std::vector<HMONITOR> screens;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR h, HDC, LPRECT, LPARAM context) -> BOOL {
            reinterpret_cast<std::vector<HMONITOR>*>(context)->push_back(h);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&screens));
    return screens;
}
HWND handle(const Item& item) { return reinterpret_cast<HWND>(_wcstoui64(item.id.c_str(), nullptr, 10)); }
Box scaleBox(Box b, Box src, Box dest) {
    return {dest.x + MulDiv(b.x - src.x, dest.w, src.w), dest.y + MulDiv(b.y - src.y, dest.h, src.h),
            MulDiv(b.w, dest.w, src.w), MulDiv(b.h, dest.h, src.h)};
}
}
void AppCore::windowAction(int cmd) {
    auto w = target;
    hide();
    if (cmd == 37 || cmd == 38) {
        keys({VK_LWIN, VK_CONTROL, WORD(cmd == 37 ? VK_LEFT : VK_RIGHT)});
        return;
    }
    if (!w || !IsWindow(w) || w == GetShellWindow() || w == GetDesktopWindow()) return;
    if (cmd == 36) {
        keys({VK_F11});
        return;
    }
    if (cmd == 25) {
        auto it = originals.find(w);
        if (it != originals.end()) {
            move(w, it->second);
            originals.erase(it);
        }
        lastWindowAction.clear();
        return;
    }
    auto b = bounds(w);
    originals.try_emplace(w, b);
    auto currentScreen = MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST);
    auto work = area(currentScreen);
    auto key = to_wstring(reinterpret_cast<UINT_PTR>(w)) + L":" + to_wstring(cmd);
    cycle = key == lastWindowAction ? (cycle + 1) % 3 : 0;
    lastWindowAction = key;
    if (cmd == 34 || cmd == 35) {
        auto screens = monitors();
        if (screens.size() <= 1) return;
        auto i = std::find(screens.begin(), screens.end(), currentScreen) - screens.begin();
        auto next = (size_t(i) + (cmd == 34 ? 1 : screens.size() - 1)) % screens.size();
        move(w, scaleBox(b, work, area(screens[next])));
    } else
        move(w, placement(cmd, b, work, gap, cycle));
}
void AppCore::saveLayout(bool room) {
    auto screens = monitors();
    Str data;
    for (auto& window : windows()) {
        auto w = handle(window);
        if (window.value.empty() || IsIconic(w)) continue;
        auto monitor = MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST);
        auto index = std::find(screens.begin(), screens.end(), monitor) - screens.begin();
        auto b = scaleBox(bounds(w), area(monitor), {0, 0, 10000, 10000});
        data += window.value + L"\t" + to_wstring(index) + L"\t" + to_wstring(b.x) + L"\t" + to_wstring(b.y) +
                L"\t" + to_wstring(b.w) + L"\t" + to_wstring(b.h) + L"\n";
    }
    if (data.empty()) {
        report(L"No visible windows");
        return;
    }
    dialog(room ? L"Name this room of visible windows." : L"Name this window layout.", {},
           [this, data, room](Str title) {
               if (!trim(title).empty())
                   saveItem(room ? Kind::Room : Kind::Layout, guid(), trim(title), data);
           });
}
void AppCore::applyLayout(const Item& item, bool retry) {
    auto data = db.scalar("SELECT body FROM items WHERE id=?", {item.id});
    if (data.empty()) return;
    auto inventory = windows();
    auto screens = monitors();
    bool room = item.kind == Kind::Room;
    std::set<HWND> placed;
    HWND first = nullptr;
    if (!retry) {
        KillTimer(hwnd, timerLayout);
        pendingLayout.reset();
        std::map<Str, Str> missing;
        Str labels;
        for (auto& row : split(data, L'\n')) {
            auto fields = split(row, L'\t');
            if (fields.size() != 6) continue;
            fs::path exe(fields[0]);
            if (lower(exe.extension().wstring()) != L".exe" || !exe.is_absolute() ||
                std::any_of(inventory.begin(), inventory.end(),
                            [&](auto& win) { return win.value == fields[0]; }))
                continue;
            missing[fields[0]] = exe.filename().wstring();
        }
        if (!missing.empty()) {
            for (auto& pair : missing) labels += (labels.empty() ? L"" : L", ") + pair.second;
            confirm(L"Open " + to_wstring(missing.size()) + L" missing applications for this layout?\n" +
                        labels,
                    [this, item, missing] {
                        hide(false);
                        for (auto& pair : missing) launch(pair.first);
                        pendingLayout = item;
                        SetTimer(hwnd, timerLayout, 2400, nullptr);
                    });
            return;
        }
    }
    if (room) beforeRoom.clear();
    auto monitor = MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST);
    hide(false);
    for (auto& row : split(data, L'\n')) {
        auto fields = split(row, L'\t');
        if (fields.size() != 6) continue;
        int index = integer(fields[1]);
        Box a = area(!room && index >= 0 && index < int(screens.size()) ? screens[index] : monitor);
        auto b = scaleBox({integer(fields[2]), integer(fields[3]), integer(fields[4]), integer(fields[5])},
                          {0, 0, 10000, 10000}, a);
        for (auto& win : inventory) {
            auto w = handle(win);
            if (win.value != fields[0] || placed.count(w)) continue;
            placed.insert(w);
            if (!first) first = w;
            if (room) beforeRoom[w] = bounds(w);
            move(w, placement(-1, b, a, 0, 0));
            break;
        }
    }
    if (!first) {
        report(L"No matching windows are open");
        return;
    }
    if (room)
        for (auto& win : inventory) {
            HWND w = handle(win);
            if (!placed.count(w) && !IsIconic(w)) {
                beforeRoom[w] = bounds(w);
                ShowWindowAsync(w, SW_MINIMIZE);
            }
        }
    bring(first);
}
}
