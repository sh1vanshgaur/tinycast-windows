#include "core.h"

namespace tc {
void AppCore::setup(int direction) {
    if (direction == 2 || setupPage + direction >= 4) {
        db.set(L"welcomed", L"1");
        backStack.clear();
        navigate(Screen::Home, {}, false);
    } else if (!direction) {
        if (setupPage == 1) record({});
        if (setupPage == 2) preference(Item(Kind::Option, L"clipboard", L"", L"", capture ? L"On" : L"Off"));
    } else {
        setupPage = std::clamp(setupPage + direction, 0, 3);
        draw();
    }
}

void AppCore::drawSetup(Canvas& c) {
    static const Str titles[]{L"Welcome to Tinycast", L"Choose a shortcut", L"Clipboard History",
                              L"You’re ready"};
    static const Str copy[]{
        L"Find apps, run commands and turn quick calculations into answers.\nEverything starts in the search "
        L"bar.",
        L"Press this shortcut anywhere to open or dismiss Tinycast.\nYou can change it later in Settings.",
        L"Keep a local history of copied text, files and images. Your history can\ninclude sensitive "
        L"information and is stored unencrypted on this PC.",
        L"Press Ctrl+K for actions on a result, or Ctrl+, to open Settings.\nThe tray icon brings Tinycast "
        L"back whenever you need it."};
    static constexpr int icons[]{0xe721, 0xe765, 0xe77f, 0xe73e};
    static constexpr unsigned colors[]{Theme::blue, Theme::purple, Theme::teal, Theme::green};
    auto color = colors[setupPage];
    c.ramp({331, 58, 88, 88}, 25, color, color, .12f);
    c.rect({331, 58, 88, 88}, 25, color, .22f, 1);
    c.symbol(icons[setupPage], {331, 58, 88, 88}, 38, 1, color);
    c.text(tr(titles[setupPage]), {40, 164, 670, 48}, 30, .99f, 1, 1);
    auto englishText = replace(copy[setupPage], L"\n", L" ");
    auto translated = tr(englishText);
    c.text(translated == englishText ? copy[setupPage] : translated, {55, 226, 640, 66}, 16, .72f, 0, 1, 0,
           true);
    if (setupPage == 0 || setupPage == 3) {
        c.rect({152, 296, 446, 48}, 14, c.ink, .055f);
        c.rect({152, 296, 446, 48}, 14, c.ink, .1f, 1);
        c.symbol(0xe721, {164, 297, 38, 46}, 16, .58f);
        c.text(setupPage == 0 ? tr(L"Search for apps and commands…") : tr(L"Try “12 km to mi”"),
               {208, 297, 230, 46}, 15, .68f, 0);
        c.text(activeChord ? keyName(activeChord) : L"Tray", {440, 297, 142, 46}, 12, .65f, 1, 2);
    } else {
        Rect option{241, 296, 268, 48};
        c.rect(option, 14, c.ink, .07f);
        c.rect(option, 14, c.ink, .11f, 1);
        c.text(setupPage == 1 ? (activeChord ? keyName(activeChord) : tr(L"Set shortcut"))
                              : tr(L"Clipboard History"),
               {260, 296, 178, 48}, 15, .95f);
        if (setupPage == 1)
            c.symbol(0xe70f, {445, 296, 47, 48}, 15, .8f);
        else {
            c.rect({451, 310, 38, 21}, 11, capture ? Theme::blue : c.ink, capture ? 1.f : .25f);
            c.rect({capture ? 470.f : 453.f, 312, 17, 17}, 9, 0xffffff);
        }
        hits.push_back({option, Click::Setup, 0});
    }
    if (setupPage == 2 && startWithoutClipboard)
        c.text(tr(L"Clipboard history paused for this session"), {55, 348, 640, 24}, 12, .72f, 1, 1);
    for (int i = 0; i < 4; ++i)
        c.rect({352 + float(i) * 13, 379, 6, 6}, 3, i == setupPage ? color : c.ink,
               i == setupPage ? 1.f : .22f);
    if (setupPage > 0) {
        c.text(L"‹   " + tr(L"Back"), {18, 409, 90, 43}, 14, .84f, 1, 1);
        hits.push_back({{18, 409, 90, 43}, Click::Setup, -1});
    }
    if (setupPage < 3) {
        c.text(tr(L"Skip"), {488, 409, 76, 43}, 14, .62f, 1, 1);
        hits.push_back({{488, 409, 76, 43}, Click::Setup, 2});
    }
    Rect button{575, 410, 148, 42};
    c.ramp(button, 16, 0x3488f7, 0x1861d2);
    c.rect(button, 16, 0xffffff, .21f, .8f);
    c.text(tr(setupPage == 3 ? L"Get Started" : L"Next") + L"   ↵", button, 14, 1, 1, 1, 0xffffff);
    hits.push_back({button, Click::Setup, 1});
}
}
