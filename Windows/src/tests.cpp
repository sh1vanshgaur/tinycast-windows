#include "core.h"
#include <psapi.h>
#include <chrono>
#include <iomanip>
#include <shlobj.h>
#include <fstream>

namespace tc {
int AppCore::test() {
    auto dir = executable().parent_path();
    scope = L"C:\\Users\\Example";
    std::ofstream log(dir / L"test.txt");
    int failures = 0, checks = 0;
    auto check = [&](bool pass, const char* message) {
        ++checks;
        if (!pass) {
            ++failures;
            log << "FAILED: " << message << std::endl;
        }
    };
    auto memory = [&](const char* phase) {
        PROCESS_MEMORY_COUNTERS_EX p{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p), sizeof p);
        log << phase << " working set " << p.WorkingSetSize / 1024 << " KiB, private commit "
            << p.PrivateUsage / 1024 << " KiB, GDI handles "
            << GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) << std::endl;
    };
    auto snapshot = [&](const wchar_t* filename) {
        check(canvas && canvas->save(dir / filename), "PNG render");
        if (canvas) {
            auto pixel =
                static_cast<DWORD*>(canvas->pixels)[canvas->width * (canvas->height / 2) + canvas->width / 2];
            check(pixel >> 24 > 200, "opaque body");
        }
    };
    auto states = powerStates();
    log << "Power capabilities available=" << states.known << " sleep=" << states.sleep
        << " hibernate=" << states.hibernate << std::endl;
    check(!systemRequest(L"unknown") && !systemRequest(L"volume-101"),
          "ignore unknown or invalid system actions");
    check(fuzzy(L"vsc", L"visual studio code") > 0, "acronym");
    check(fuzzy(L"cat", L"cat") > fuzzy(L"cat", L"catch"), "exact before prefix");
    check(fuzzy(L"app", L"my app") > fuzzy(L"app", L"myapp"), "word start");
    check(fuzzy(L"ax", L"cat") < 0, "unmatched");
    check(nearWord(L"spoitfy", L"spotify") && nearWord(L"spotfy", L"spotify"), "swap and deletion");
    check(nearWord(L"spotiffY", L"spotify") == false && nearWord(L"spottify", L"spotify") &&
              nearWord(L"spotifx", L"spotify music"),
          "one insertion or replacement");
    check(!nearWord(L"cmd", L"cmx") && !nearWord(L"spitfy", L"spotify"), "avoid weak typo hits");
    check(convertClip(L"foo Bar", Conversion::Upper) == L"FOO BAR" &&
              convertClip(L"FOO Bar", Conversion::Lower) == L"foo bar",
          "convert clipboard case");
    check(convertClip(L"don'T PANIC", Conversion::Title) == L"Don't Panic", "title case apostrophe");
    check(convertClip(L" one \t two\r\n  three  ", Conversion::Clean) == L"one two\r\nthree",
          "normalize whitespace");
    check(convertClip(L"(https://example.org/a(b)). More HTTP://site.org/q?a=b!", Conversion::Links) ==
              L"https://example.org/a(b)\r\nHTTP://site.org/q?a=b",
          "extract links and trim punctuation");
    check(convertClip(L"no links", Conversion::Links).empty(), "no link returns empty");
    auto duration = countdown(L"timer 1h30m10s Green Tea");
    check(duration && duration->seconds == 5410 && duration->label == L"Green Tea", "compound timer");
    duration = countdown(L"remind me to call Sam in 20 minutes");
    check(duration && duration->seconds == 1200 && duration->label == L"call Sam",
          "reminder preserves label");
    check(!countdown(L"timer 0m") && !countdown(L"timer 31d") && !countdown(L"timer -5s") &&
              !countdown(L"timer 1z") && !countdown(L"timer 999999999999999h"),
          "reject invalid timers");
    check(!applyDisplay(db, LR"({"transparency":"95"})") && !applyDisplay(db, LR"({"accent":"invisible"})"),
          "reject invalid visual preferences");
    {
        Item entry(Kind::Command, L"clips", L"Clipboard History", L"", L"", L"copy paste");
        check(entry.match(L"history clip") > 62000, "reverse title words and prefixes");
        check(entry.match(L"paste  history") > 0 && entry.match(L"paste missing") < 0,
              "require every search word across synonyms and title");
        check(entry.match(L"clipboard history") > entry.match(L"history clipboard"),
              "exact phrase outranks rearranged words");
        check(entry.match(L"ch", L"ch") > entry.match(L"clipboard history"), "explicit alias wins");
        check(firstArgument(L"example.org/{selection}/{query | uppercase}") == L"Argument",
              "locate query without resolving private placeholders");
        check(firstArgument(L"{clipboard}/{argument name=\"Search Term\"}/{argument name=\"Other\"}") ==
                  L"Search Term",
              "first named input is the inline field");
        check(firstArgument(L"{clipboard}/{date}/{argument").empty(), "ignore unfinished template");
    }
    check(encode(L"a b/Å") == L"a%20b%2F%C3%85", "URL encoding");
    auto substitute = [](const Str& s) -> std::optional<Str> {
        if (s == L"query") return L" hello world ";
        return {};
    };
    check(expand(L"{query | trim | uppercase}/{other}", substitute, encode, true) == L"HELLO%20WORLD/{other}",
          "template pipeline");
    auto calc = [&](Str q, Str answer) {
        auto result = evaluate(q, {{L"usd", 1}, {L"eur", .8}}, 1700000000);
        check(result && result->text == answer, utf8(q).c_str());
    };
    calc(L"2+3*4", L"14");
    calc(L"2^3^2", L"512");
    calc(L"sqrt(144)", L"12");
    calc(L"25% of 80", L"20");
    calc(L"1kg + 500g to g", L"1500");
    calc(L"1 hr 30 min", L"1.5");
    calc(L"1 m - 20 cm", L"0.8");
    calc(L"50 percent off 40", L"20");
    calc(L"log 81 base 3", L"4");
    calc(L"median 3, 1, 2, 7", L"2.5");
    calc(L"sum of 10, 2+3, 5", L"20");
    calc(L"24px to rem", L"1.5");
    calc(L"2 * 5kg", L"10");
    calc(L"2 bar to pa", L"200000");
    calc(L"2 squared plus 4", L"8");
    check(color(L"rgb(170, 187, 204)") == 0xaabbccu, "RGB input");
    check(!color(L"rgb(0, 256, 0)"), "reject invalid channels");
    calc(L"200 + 10%", L"220");
    calc(L"32 f to c", L"0");
    calc(L"2 km in m", L"2000");
    calc(L"1 gb to mb", L"1000");
    auto tokyo = clockResult(L"12:45 utc to tokyo");
    check(tokyo && tokyo->text == L"21:45", "Windows time zone conversion");
    auto india = clockResult(L"3 pm india in utc");
    check(india && india->text == L"09:30", "half-hour zone conversion");
    check(!clockResult(L"26:15 london to tokyo"), "invalid time rejected");
    calc(L"50 usd to eur", L"40");
    calc(L"USD in EUR", L"0.8");
    calc(L"$1,200.50 to euros", L"960.4");
    calc(L"USD 45 EUR", L"36");
    calc(L"convert €20 in dollars", L"25");
    calc(L"₹1,200 split 3", L"400");
    calc(L"15% tip on $80", L"12");
    calc(L"15% tip on $80 split 2", L"46");
    calc(L"1,00,000 split 4", L"25000");
    check(!evaluate(L"1,23 split 4", {}, 0) && !evaluate(L"$12 split 0", {}, 0) &&
              !evaluate(L"50 split -2", {}, 0), "reject malformed bills");
    check(!evaluate(L"15% tip on", {}, 0) && !evaluate(L"1.2.3 usd to inr", {}, 0) &&
              !evaluate(L"1.2.3 split 3", {}, 0), "partial money input");
    auto fx = evaluate(L"₹1,00,000 to usd", {{L"inr", 80}, {L"usd", 1}}, 0);
    check(fx && fx->text == L"1250" && fx->unit == L"USD" && fx->currencyFrom == L"INR",
          "rupee prefix with Indian grouping");
    auto rupees = currencyLabel(L"2322.57", L"INR", "en");
    check(rupees.amount == L"₹ 2,322.57" && rupees.name == L"Indian Rupee",
          "rupee symbol, grouped value and full currency name");
    check(currencyLabel(L"464.3", L"INR", "en").amount == L"₹ 464.30" &&
              currencyLabel(L"12345678", L"INR", "en").amount == L"₹ 1,23,45,678.00",
          "retain paise and group by lakhs and crores");
    check(currencyLabel(L"-01,234,567.5", L"USD", "en").amount == L"−$ 1,234,567.50" &&
              currencyLabel(L"+.125", L"USD", "en").amount == L"$ 0.125",
          "group signed dollar amounts without changing fractional input");
    check(currencyLabel(L"1234", L"JPY", "en").amount == L"¥ 1,234" &&
              currencyLabel(L"1234.5", L"KWD", "en").amount.find(L"1,234.500") != Str::npos,
          "use the currency's minor units for padding");
    check(currencyLabel(L"0.00004", L"USD", "en").amount == L"$ 0.00004" &&
              currencyLabel(L"1.2e+15", L"USD", "en").amount == L"$ 1.2e+15",
          "small values and scientific notation keep their precision");
    auto precise = evaluate(L"convert $12,345.678 to eur", {{L"usd", 1}, {L"eur", .8}}, 0);
    check(precise && precise->sourceAmount == L"12,345.678" && precise->text == L"9876.54",
          "keep source precision separate from the converted amount");
    fx = evaluate(L"rs. 100", {{L"inr", 80}, {L"usd", 1}}, 0, L"usd");
    check(fx && fx->text == L"1.25", "convert bare amount to local currency");
    fx = evaluate(L"1 USD to INR", {}, 0);
    check(fx && fx->text.empty() && fx->currencyFrom == L"USD", "no quote without a rate table");
    check(!evaluate(L"word to USD", {}, 0) && !evaluate(L"usd", {}, 0, L"inr"), "leave searches alone");
    check(!evaluate(L"2 pounds", {}, 0, L"usd") && evaluate(L"2 pounds to kg", {}, 0, L"usd"),
          "preserve weight conversions");
    auto fine = evaluate(L"1 VND to USD", {{L"usd", 1}, {L"vnd", 25000}}, 0);
    check(fine && std::abs(_wtof(fine->text.c_str()) - 0.00004) < 1.e-12, "small rates stay nonzero");
    check(parseRates(L"{}", 1700000000).quotes.empty() &&
              parseRates(LR"({"success":true,"timestamp":1700000000,"source":"USD","quotes":{"USDEUR":0.9,"USDINR":-2}})", 1700000000).quotes.empty(),
          "reject invalid and incomplete exchange tables");
    {
        constexpr time_t fetched = 1700000000;
        CurrencyCard card{{}, {}, fetched, false};
        auto captionAt = [&](time_t age) {
            card.updateCaption(language, fetched + age);
            return card.caption;
        };
        check(captionAt(0) == L"Updated less than a minute ago" &&
                  !card.updateCaption(language, fetched + 59), "avoid redrawing the same rate age");
        check(captionAt(60) == L"Updated 1 minute ago" && captionAt(3599) == L"Updated 59 minutes ago",
              "singular and plural minutes since rate refresh");
        check(captionAt(3600) == L"Updated 1 hour ago" && captionAt(86399) == L"Updated 23 hours ago",
              "relative exchange rate hours");
        check(captionAt(86400) == L"Updated 1 day ago" && captionAt(172800) == L"Updated 2 days ago",
              "relative exchange rate days");
        card.cached = true;
        check(captionAt(300) == L"Cached · 5 minutes ago", "cached rate keeps its original age");
        check(captionAt(-1) == L"Cached", "clock rollback never displays a future age");
        card.updated = 0;
        check(captionAt(90) == L"Cached", "missing timestamp does not invent a rate age");
    }
    std::tm leap{};
    leap.tm_year = 124;
    leap.tm_mon = 1;
    leap.tm_mday = 28;
    leap.tm_hour = 12;
    leap.tm_isdst = -1;
    auto leapNow = mktime(&leap);
    auto until = evaluate(L"days until 2024-03-01", {}, leapNow);
    auto since = evaluate(L"days since 2024-02-18", {}, leapNow);
    check(until && until->text == L"2" && since && since->text == L"10" &&
              !evaluate(L"days since 2024-02-30", {}, leapNow), "count days across leap day");
    auto shifted = evaluate(L"in 2 days", {}, leapNow);
    check(shifted && shifted->text.find(L"March") != Str::npos, "relative date shortcut");
    check(!evaluate(L"1/0", {}, 0), "zero division");
    check(!evaluate(L"1 kg to m", {}, 0), "invalid unit");
    check(!evaluate(L"notepad", {}, 0), "non-math");
    check(color(L"#abc") == 0xaabbccu, "short color");
    Box screenArea{-1920, 15, 1920, 1040}, initial{-1880, 20, 820, 630};
    for (int cmd = 0; cmd < 34; ++cmd) {
        auto b = placement(cmd, initial, screenArea, 8, 0);
        check(b.w > 0 && b.h > 0 && b.x >= -1920 && b.x + b.w <= 0 && b.y >= 15 && b.y + b.h <= 1055,
              "placement in display");
    }
    check(placement(1, initial, screenArea, 0, 0).x == -960, "right half");
    check(placement(0, initial, screenArea, 0, 1).w == 1280, "halves cycle");
    auto emojis = emojiData(0);
    check(emojis.size() == 2136, "emoji catalog count");
    check(!emojis.empty() && emojis.front().title == L"grinning face", "emoji resource");
    Items().swap(emojis);
    check(db.set(L"special", L"⚡'✓") && db.get(L"special") == L"⚡'✓", "UTF-16 SQLite roundtrip");
    history.db.exec("INSERT INTO clips VALUES(0,'Pinned text',1,1,NULL)");
    history.db.exec("INSERT INTO clips VALUES(0,'Old text',1,0,NULL)");
    history.db.exec("INSERT INTO clips VALUES(0,'Hello Tinycast',strftime('%s','now'),0,NULL)");
    history.prune();
    check(history.list({}).size() == 2, "retention keeps pins");
    check(history.list(L"hello").size() == 1, "clipboard search");
    history.insert(0, L"formatted text", {1, 2, 3});
    check(history.list(L"formatted").front().detail == L"Rich Text", "formatted clipboard record");
    history.insert(2, L"bitmap", {1, 2, 3});
    history.db.exec("UPDATE recognition SET content='fixture words'");
    check(history.list(L"fixture words").size() == 1, "search recognized image");
    history.db.exec("DELETE FROM clips WHERE kind=2 OR body='formatted text'");
    check(history.db.scalar("SELECT count(*) FROM recognition") == L"0",
          "forget recognized text on deletion");
    check(thumbnail(Bytes(1024), 64).pixels.empty(), "reject invalid bitmap");
    BITMAPINFOHEADER dib{};
    dib.biSize = sizeof dib;
    dib.biPlanes = 1;
    dib.biWidth = 4;
    dib.biHeight = 2;
    dib.biBitCount = 32;
    Bytes bytes(sizeof dib + 32, 255);
    memcpy(bytes.data(), &dib, sizeof dib);
    auto thumb = thumbnail(bytes, 2);
    check(thumb.width == 2 && thumb.height == 1 && thumb.pixels[0] == 0xffffffff, "bounded thumbnail");
    wchar_t root[MAX_PATH]{};
    GetWindowsDirectoryW(root, MAX_PATH);
    auto add = [&](Str title, Str path) {
        installed.emplace_back(Kind::App, title, title, (fs::path(root) / path).wstring(), L"Application");
        ranking[title].favorite = int(installed.size());
    };
    add(L"File Explorer", L"explorer.exe");
    add(L"Windows PowerShell", L"System32\\WindowsPowerShell\\v1.0\\powershell.exe");
    add(L"Notepad", L"System32\\notepad.exe");
    add(L"Calculator", L"System32\\calc.exe");
    for (int i = 0; i < 500; ++i)
        installed.emplace_back(Kind::App, to_wstring(i), L"Test application " + to_wstring(i), L"",
                               L"Application");
    buildCatalog();
    memory("Hidden, 504 fixture apps");
    show();
    check(visible && canvas && rows.size() > 550, "full palette created");
    check(current() && current()->title == L"File Explorer", "first favorite");
    check(iconJob.valid(), "fresh Shell icons queued without blocking presentation");
    finishIcons();
    snapshot(L"palette.png");
    if (canvas) {
        auto readPixels = [&] {
            auto p = static_cast<unsigned*>(canvas->pixels);
            return std::vector<unsigned>(p, p + canvas->width * canvas->height);
        };
        auto original = readPixels();
        auto areaRect = canvas->caretArea;
        SendMessageW(hwnd, WM_TIMER, timerCaret, 0);
        auto after = readPixels();
        int differences = 0;
        bool isolatedCaret = true;
        for (int i = 0; i < int(after.size()); ++i)
            if (after[i] != original[i]) {
                ++differences;
                if (!PtInRect(&areaRect, POINT{i % canvas->width, i / canvas->width})) isolatedCaret = false;
            }
        check(isolatedCaret && differences > 0 && differences < 512, "blink updates only the caret strip");
        SendMessageW(hwnd, WM_TIMER, timerCaret, 0);
        check(original == readPixels(), "caret blink restores exact pixels");
    }
    if (canvas) {
        POINT zero{};
        SIZE size{canvas->width, canvas->height};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        check(UpdateLayeredWindow(hwnd, nullptr, nullptr, &size, canvas->dc, &zero, 0, &blend, ULW_ALPHA) !=
                  0,
              "layered window surface presentation");
    }
    SendMessageW(edit, WM_CHAR, 'q', 0);
    check(query == L"q", "Win32 edit notifications");
    setQuery(L"");
    changed();
    check(canvas && canvas->icons.size() == 4 &&
              std::all_of(canvas->icons.begin(), canvas->icons.end(), [](auto& i) { return bool(i.second); }),
          "native app icons");
    memory("Open");
    if (canvas) {
        Bitmap screenImage;
        screenImage.width = canvas->width;
        screenImage.height = canvas->height;
        auto pixels = static_cast<unsigned*>(canvas->pixels);
        screenImage.pixels.assign(pixels, pixels + canvas->width * canvas->height);
        auto text = lower(recognize(screenImage));
        log << "Windows OCR on rendered fixture: " << (text.empty() ? "unavailable" : "available")
            << std::endl;
        if (!text.empty()) check(text.find(L"notepad") != Str::npos, "OCR readable application label");
    }
    setQuery(L"clipboard");
    changed();
    check(current() && current()->id == L"clipboard-history", "search result");
    handleKey(VK_RETURN, false, false, false);
    check(screen == Screen::Clipboard && current() && current()->value == L"1", "activate clipboard");
    snapshot(L"clipboard.png");
    {
        Str prefix(16383, L'x');
        auto original = prefix + L"🚀 and more";
        history.insert(0, original);
        loadSource();
        filter();
        select(1);
        check(current() && preview == prefix + L"…" && history.full(current()->id) == original,
              "preview truncation preserves UTF-16 pairs and original clipboard data");
        history.db.exec("DELETE FROM clips WHERE body=?", {original});
        loadSource();
        filter();
    }
    handleKey(VK_TAB, true, false, true);
    check(rows.size() == 1 && current()->value == L"1", "filter pinned clips");
    back();
    check(query == L"clipboard" && screen == Screen::Home, "return query restored");
    setQuery(L"125 * 1.2");
    changed();
    check(current() && current()->value == L"150", "inline answer");
    snapshot(L"calculator.png");
    navigate(Screen::Emoji);
    check(rows.size() > 2000, "emoji grid populated");
    snapshot(L"emoji.png");
    if (canvas) {
        auto pixels = static_cast<const DWORD*>(canvas->pixels);
        // A grid row intersects this strip. None of its pixels may bleed through the footer.
        bool clean = true;
        for (int y = 432; y <= 441; ++y)
            for (int x = 58; x < 408; ++x) {
                auto pixel = pixels[int((Theme::shadow + float(y)) * scale) * canvas->width +
                                    int((Theme::shadow + float(x)) * scale)];
                if ((pixel & 255) > 31 || ((pixel >> 8) & 255) > 31 || ((pixel >> 16) & 255) > 31)
                    clean = false;
            }
        check(clean, "emoji grid fades before footer");
    }
    memory("Emoji grid");
    setQuery(L"rocket");
    changed();
    check(!rows.empty(), "emoji searchable");
    back();
    navigate(Screen::Settings);
    snapshot(L"settings.png");
    std::set<Str> sections;
    bool grouped = true;
    for (auto& row : rows)
        if (!row.heading.empty() && !sections.insert(row.heading).second) grouped = false;
    check(grouped && sections.size() >= 10, "settings sections appear exactly once");
    check(std::all_of(hits.begin(), hits.end(),
                      [&](auto& hit) {
                          return hit.click != Click::Select || hit.rect.y + hit.rect.h <= listBottom() + .01f;
                      }),
          "result click targets stop above floating controls");
    select(int(rows.size()) - 1);
    check(rows.back().y + rows.back().height - offset <= listBottom() - listTop() + .01f,
          "last row is fully visible");
    light = true;
    resize();
    draw();
    snapshot(L"settings-light.png");
    light = false;
    resize();
    draw();
    back();
    setQuery(L"");
    changed();
    compact = true;
    resize();
    draw();
    check(panelHeight == 56, "compact");
    snapshot(L"compact.png");
    light = true;
    resize();
    draw();
    check(canvas && canvas->light, "light appearance");
    snapshot(L"light.png");
    light = false;
    widgets = true;
    resize();
    draw();
    check(panelHeight == 128, "compact widgets");
    setQuery(L"notepad");
    changed();
    check(panelHeight == 475 && current() && current()->id == L"Notepad", "expand on query");
    menu(false);
    check(action == 0 && actions.size() >= 4, "actions menu");
    snapshot(L"actions.png");
    back();
    hide();
    check(!canvas && source.empty() && rows.empty() && !visible, "hide teardown");
    SendMessageW(hwnd, WM_TIMER, timerGraphics, 0);
    check(!textFactory && !graphicsFactory && recentPanel.image.pixels.empty(),
          "release graphics and backdrop after idle timeout");
    memory("After hide");
    compact = false;
    widgets = false;
    for (int i = 0; i < 4; ++i) {
        screen = Screen::Emoji;
        loadSource();
        filter();
        screen = Screen::Home;
        Items().swap(source);
        std::vector<Row>().swap(rows);
    }
    memory("4 model-only cycles");
    for (int i = 0; i < 4; ++i) {
        show();
        hide();
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    memory("4 launcher-only cycles");
    show();
    navigate(Screen::Emoji);
    for (int i = 0; i < 80; ++i) draw();
    memory("80 repeated emoji renders");
    check(glyphs.count < 100, "visible emoji cache reused");
    check(!glyphs.cells.empty(), "glyph bitmaps populated");
    hide();
    DWORD baseline = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 1; i <= 32; ++i) {
        show();
        navigate(Screen::Emoji);
        if (i == 32) memory("Open at cycle 32");
        hide();
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (i == 1 || i == 4 || i == 12 || i == 24) {
            log << "Cycle " << i << " ";
            memory("hidden");
        }
    }
    check(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= baseline + 2,
          "no GDI handle leak on repeated use");
    memory("Immediately after 32 rapid cycles");
    SendMessageW(hwnd, WM_TIMER, timerGraphics, 0);
    memory("After 32 open / emoji / hide cycles");
    show();
    navigate(Screen::Emoji);
    for (int i = 0; i < 20; ++i) {
        select(i * 60);
        if (i % 5 == 4) memory("Scrolling");
    }
    memory("After scrolling through 1200 emoji");
    log << "Slowest glyph batch " << glyphs.slowestBatch << " ms" << std::endl;
    check(glyphs.cells.size() <= 160, "glyph cache bounded");
    PROCESS_MEMORY_COUNTERS stats{};
    GetProcessMemoryInfo(GetCurrentProcess(), &stats, sizeof stats);
    check(stats.WorkingSetSize <= 100 * 1024 * 1024, "main working set after scrolling below 100 MiB");
    hide();
    {
        FileIndex index;
        auto files = index.search(dir, L"tinycast.exe", serial, serial.load());
        check(!files.empty() && files.front().name == L"tinycast.exe", "file index and exact ranking");
        auto filtered = index.search(dir, L"palette png", serial, serial.load());
        check(!filtered.empty() && filtered.front().name == L"palette.png", "multi-term file search");
        check(index.search(dir, L"test", serial, serial.load() + 1).empty(), "cancel stale file searches");
    }
    {
        Db archiveDb;
        check(archiveDb.open(L":memory:") && archiveDb.init(), "backup target");
        Str json = LR"([{"name":"Docs","link":"https://example.org/{query}"}])";
        check(importData(archiveDb, json, true) == 1, "import macOS quicklinks");
        check(importData(archiveDb, exportData(archiveDb, true), true) == 0, "deduplicate links");
        archiveDb.set(L"scripts", L"1");
        archiveDb.set(L"columns", L"7");
        archiveDb.set(L"cards", L"memory,battery,clipboard");
        archiveDb.set(L"expansion", L"1");
        archiveDb.exec("INSERT INTO consent VALUES('private')");
        archiveDb.exec("INSERT INTO ranking(id,alias,fav,chord) SELECT id,'alias123',1,106 FROM items");
        archiveDb.exec("INSERT INTO items VALUES('d',?,'No export','private')",
                       {to_wstring(int(Kind::QuickAction))});
        check(exportData(archiveDb, false).find(L"private") == Str::npos,
              "omit private prompts and link consent");
        check(importData(db, exportData(archiveDb, false), false) == 1, "Windows export roundtrip");
        check(db.get(L"columns") == L"7" && db.get(L"scripts").empty(), "import cannot grant capabilities");
        check(db.get(L"cards") == L"memory,battery,clipboard" && db.get(L"expansion").empty(),
              "transfer cards without enabling keyword expansion");
        check(db.scalar("SELECT alias FROM ranking JOIN items USING(id) WHERE chord=0 AND fav>0") ==
                  L"alias123",
              "remap favorites without binding hotkeys");
        check(importData(db, L"{}", false) == -1, "reject malformed archive");
    }
    {
        folder = dir / guid();
        fs::create_directories(folder / L"Notes");
        editor(Kind::Note, L"Test.md", L"Test", L"# Native note\n**Bold**");
        check(editors.size() == 1, "floating Markdown editor created");
        if (!editors.empty()) {
            HWND w = *editors.begin();
            auto field = FindWindowExW(w, nullptr, L"RICHEDIT50W", nullptr);
            check(field != nullptr, "RichEdit initialized");
            SetWindowTextW(field, L"## Test\r\n**Test**");
            SendMessageW(w, WM_TIMER, 1, 0);
            SendMessageW(w, WM_COMMAND, 1, 0);
            SendMessageW(w, WM_CLOSE, 0, 0);
            check(readFile(folder / L"Notes" / L"Test.md") == L"## Test\n**Test**",
                  "Markdown source persists");
            check(editors.empty(), "editor released");
        }
        std::error_code ec;
        fs::remove(folder / L"Notes" / L"Test.md", ec);
        fs::remove(folder / L"Notes", ec);
        fs::remove(folder, ec);
    }
    auto catalogApps = apps();
    log << "Apps discovered " << catalogApps.size() << std::endl;
    check(!catalogApps.empty(), "Windows application discovery");
    if (!catalogApps.empty()) {
        int valid = 0;
        for (auto& item : catalogApps) {
            if (item.value.find(L"::{") == 0 || item.value.find(L":\\") == 1 ||
                item.value.find(L"shell:AppsFolder") == 0)
                ++valid;
        }
        log << "Applications with launch identities "
            << std::count_if(catalogApps.begin(), catalogApps.end(),
                             [](auto& app) { return bool(app.identity); })
            << std::endl;
        log << "Shell parsing names or paths " << valid << std::endl;
        int resolved = 0;
        for (auto& item : catalogApps) {
            PIDLIST_ABSOLUTE pidl = nullptr;
            ComPtr<IShellItem> shell;
            if (!item.shellId.empty()) {
                auto ref = reinterpret_cast<PCIDLIST_ABSOLUTE>(item.shellId.data());
                if (SUCCEEDED(SHCreateItemFromIDList(ref, IID_PPV_ARGS(&shell)))) ++resolved;
            } else if (SUCCEEDED(SHParseDisplayName(item.value.c_str(), nullptr, &pidl, 0, nullptr)))
                ++resolved;
            CoTaskMemFree(pidl);
        }
        log << "Resolved by the Shell " << resolved << std::endl;
        check(resolved == int(catalogApps.size()), "Shell launch target resolution");
    }
    memory("After Windows app discovery");
    // Report timing without making correctness depend on machine speed or load.
    installed = std::move(catalogApps);
    buildCatalog();
    auto benchmark = [&](const char* phase, int count, auto run) {
        using Clock = std::chrono::steady_clock;
        auto cpu = [] {
            FILETIME created{}, exited{}, kernel{}, user{};
            GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
            auto ms = [](FILETIME t) {
                return double((uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000;
            };
            return ms(kernel) + ms(user);
        };
        std::vector<double> samples;
        double total = 0, start = cpu();
        for (int i = 0; i < count; ++i) {
            auto t = Clock::now();
            run(i);
            auto value = std::chrono::duration<double, std::milli>(Clock::now() - t).count();
            if (iconJob.valid() && iconJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                finishIcons();
            samples.push_back(value);
            total += value;
        }
        double processTime = cpu() - start;
        std::sort(samples.begin(), samples.end());
        log << std::fixed << std::setprecision(3) << "Benchmark " << phase << " n=" << count
            << " mean_ms=" << total / count << " p50_ms=" << samples[count / 2]
            << " p95_ms=" << samples[(count * 95 - 1) / 100] << " cpu_ms=" << processTime << std::endl;
    };
    compact = widgets = false;
    show();
    benchmark("home", 40, [&](int) { draw(); });
    benchmark("caret", 64, [&](int) { SendMessageW(hwnd, WM_TIMER, timerCaret, 0); });
    benchmark("selection", 40, [&](int i) { select(i % 4); });
    benchmark("typing", 80, [&](int i) {
        int index = i % 16;
        WPARAM key = index < 8 ? WPARAM(L"notepads"[index]) : VK_BACK;
        SendMessageW(edit, WM_CHAR, key, 1);
        SendMessageW(edit, WM_KEYUP, key == VK_BACK ? VK_BACK : WPARAM(towupper(wchar_t(key))), 1);
    });
    check(query.empty(), "benchmark search returns to empty query");
    benchmark("filter", 64, [&](int i) {
        query = Str(L"notepads").substr(0, i % 9);
        filter();
    });
    benchmark("typo-search", 64, [&](int i) {
        query = i % 2 ? L"notpead" : L"spoitfy";
        filter();
    });
    benchmark("word-search", 64, [&](int i) {
        query = i % 2 ? L"history clip" : L"half left";
        filter();
    });
    rates = {{L"usd", 1}, {L"inr", 80}, {L"eur", 0.8}};
    benchmark("cached-currency", 64, [&](int i) {
        query = i % 2 ? L"₹1,200 to EUR" : L"$10 in INR";
        filter();
    });
    check(current() && current()->value == L"12" && !rateJob.valid(), "cached conversions without a worker");
    rates.clear();
    benchmark("text-tool", 64, [&](int i) {
        query = i % 2 ? L"words This is Tinycast" : L"cleanurl https://example.org/?utm_source=test&n=1";
        filter();
    });
    check(current() && current()->value == L"3 words · 16 characters" && !extensions.live,
          "inline text tools without a child process");
    query.clear();
    filter();
    benchmark("resize", 40, [&](int) { resize(); });
    while (iconJob.valid()) finishIcons();
    check(iconCache.size() <= 48, "bounded Shell icon cache");
    benchmark("reopen", 12, [&](int) {
        hide();
        show();
    });
    check(!recentPanel.image.pixels.empty() && recentPanel.image.pixels.size() <= 262144,
          "rapid reopen cache stays within one MiB");
    benchmark("reopen-after-idle", 8, [&](int) {
        hide();
        SendMessageW(hwnd, WM_TIMER, timerGraphics, 0);
        show();
    });
    navigate(Screen::Emoji);
    benchmark("emoji-scroll", 36, [&](int i) { select(i * columns + 6 * columns); });
    hide();
    if (iconJob.valid()) finishIcons();
    check(glyphs.cells.size() <= 64, "trim emoji cache to one viewport while hidden");
    check(!canvas && iconCache.size() <= 48, "icon worker cannot reopen hidden surface");
    SendMessageW(hwnd, WM_TIMER, timerGraphics, 0);
    memory("After benchmark");
    log << checks << " checks, " << failures << " failures" << std::endl;
    DestroyWindow(hwnd);
    return failures || !log ? 1 : 0;
}
}
