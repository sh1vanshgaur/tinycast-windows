#pragma once
#include "canvas.h"
#include "services.h"
#include <future>
#include <set>

namespace tc {
enum class Screen {
    Home,
    Clipboard,
    Emoji,
    Calc,
    Settings,
    Hidden,
    Switch,
    Menu,
    Files,
    Notes,
    Snippets,
    Links,
    Scripts,
    Layouts,
    Chat,
    Chats,
    Prompt,
    Confirm,
    Record,
    Shortcuts,
    Widgets,
    Trash,
    Dictionary,
    Welcome,
    ExtensionManager,
    ForceQuit,
    Extension,
    Servers,
    Languages,
    Schedule,
    Timers
};
enum class Click { Filter, Select, Run, Menu, Actions, Back, Quick, Option, Widget, Field, Setup };
struct Hit {
    Rect rect;
    Click click;
    int index;
};
struct Row {
    Item item;
    Str heading;
    float y = 0, height = Theme::row;
    int col = 0;
};
struct Action {
    Str title, shortcut;
    int icon;
    std::function<void()> run;
};
struct ReturnPoint {
    Screen screen;
    Str query;
    int selected;
};
struct Card {
    Str id, title, command;
    int icon;
    unsigned tint;
};
const std::vector<Card>& gallery();
struct LookResult {
    Str text, info;
    Bitmap image;
};
struct AppWindow {
    HWND window;
    DWORD pid;
    Str path;
    bool valid() const;
};
struct QuitTarget {
    AppWindow app;
    FILETIME created;
};
enum class AppAction { Switch, New, Quit, Restart, Admin };
struct Editor;
struct CurrencyCard {
    CurrencyLabel from, to;
    time_t updated;
    bool cached;
    Str caption{};
    bool updateCaption(const Language& language, time_t now);
};
struct AppCore {
    HWND hwnd = nullptr, edit = nullptr, target = nullptr;
    fs::path folder, scope;
    Db db;
    History history;
    Rates rates;
    std::optional<CurrencyCard> currencyCard;
    Str homeCurrency, rateDate;
    time_t rateTime = 0, rateAttempt = 0;
    bool ratesEnabled = false, rateFailed = false, rateDiscard = false;
    Str testRateUrl;
    void requestRates();
    void finishRates();
    Language language;
    Str tr(const Str& value) const { return language.text(value); }
    void translate(Items& items);
    void services(bool startup = false);
    void integrationSettings();
    bool integrationPreference(const Item& item);
    bool integrationCommand(const Str& id);
    bool serviceEvent(UINT message, WPARAM param);
    void stopServices();
    Extensions extensions;
    void extensionManager();
    void addUtilities();
    void runUtility(const Item& item, bool copy);
    void fillUtility(Item& item, const Str& argument) const;
    void scanExtensions();
    void enterExtension(const Str& id, Values args = {}, size_t field = 0);
    void extensionFrame();
    void extensionAction(const Str& id);
    void stopExtension();
    void extensionSearch();
    void extensionSelect();
    std::shared_ptr<ToolApproval> pendingTool;
    std::set<Str> chatGrants;
    void configureTools();
    void toolRequest();
    void serverSettings();
    void addServer(bool local);
    void serverAction(const Str& id);
    std::future<Str> probe;
    std::atomic<bool> stopProbe{false};
    Cloud cloud;
    void syncCloud(bool setup = false);
    void queueSync();
    void finishSync();
    void disconnect();
    Updates updates;
    void checkUpdates(bool manual);
    void finishUpdate();
    std::unique_ptr<DirectoryWatch> calendarWatch;
    std::set<Str> joined;
    time_t armed = 0;
    Str nextMeeting;
    Items meetings;
    void calendarTick(time_t now);
    void addMeetings(Items& list, bool emptyQuery);
    void meetingDetails(Item item);
    void localizeSettings();
    std::map<Str, Rank> ranking;
    std::map<int, Str> hotkeys;
    Items catalog, installed, source, found;

    Strings recentSearches;
    Str searchDraft;
    int historyPosition = -1;
    bool rememberSearches = true;
    void rememberQuery();
    void recall(int step);
    void transformClip(const Str& id, Conversion mode);
    void startCountdown(const Countdown& alarm);
    void refreshAlarms();
    void cancelAlarm(const Item& item);

    bool looking = false, lookSpace = false, blockSpace = false;
    unsigned lookGeneration = 0, lookTicket = 0;
    Str lookPath;
    LookResult look;
    std::future<LookResult> lookJob;
    void startLook(bool space = false);
    void closeLook();
    void finishLook();
    void drawLook(Canvas& c);

    std::vector<AppWindow> appWindows(const Item& item) const;
    void appAction(Item item, AppAction mode);
    void loadQuitTargets();
    void forceQuit(const Item& item);
    std::map<Str, QuitTarget> quitTargets;
    bool inlineQuit = false;
    std::set<DWORD> testQuitPids;
    void checkRestart();
    std::vector<AppWindow> closing;
    std::optional<Item> relaunch;
    ULONGLONG closeDeadline = 0;
    HWND testAppWindow = nullptr;
    std::optional<AppAction> testAppAction;

    int transparency = 0;
    unsigned highlight = Theme::blue;
    bool animations = false;
    ULONGLONG animationStart = 0;
    void animate();
    std::shared_ptr<FileIndex> fileIndex;
    std::unique_ptr<DirectoryWatch> mirror;
    std::future<Str> mirrorJob;
    Str mirrored, localPreferences;
    bool mirrorBusy = false, mirrorPending = false;
    void syncMirror(bool initial = false);
    void finishMirror();
    void mirrorChanged();
    std::optional<Str> fileTerm() const;
    void stopFiles();
    void openFileSearch();
    void showInExplorer(const Item& item);
    void invalidateFiles();
    bool noteBusy(const Str& id);
    void moveNote(Item item, bool restore);
    void renameItem(Item item);
    int pasteLeft = 0;
    HWINEVENTHOOK expansionHook = nullptr;
    Values keywords;
    Values linkArguments;
    static Str firstArgument(View body);
    void configureExpansion();
    void expandKeyword(HWND field);
    std::future<Items> definitionJob;
    Str lookup;
    void define();
    struct ChatLine {
        bool user;
        Str body;
        Paragraph block;
    };
    std::vector<ChatLine> transcript;
    Paragraph lastAnswer, previewBlock;
    float previewScroll = 0, previewMax = 0;
    void setAnswer(Str text);
    void drawChat(Canvas& c);
    void loadTranscript();
    void useCommand(Item item, Strings params = {});
    void route(const Str& url);
    void readAgenda();
    Items schedule();
    Items agenda;
    std::future<Items> agendaJob;
    Str agendaPath;
    bool agendaPending = false;
    std::shared_ptr<Reply> reply;
    void streamReply();
    void cancelReply();
    std::future<Items> appJob, fileJob;
    std::future<Str> aiJob, ocrJob;
    Str ocrId, ocrToken, ocrDestination;
    void indexImage(Str id = {});
    void finishImage();
    std::future<RateSnapshot> rateJob;
    std::atomic<unsigned> serial{0};
    unsigned fileTicket = 0;
    bool pendingFiles = false;
    ComPtr<ID2D1Factory> graphicsFactory;
    ComPtr<IDWriteFactory> textFactory;
    PanelStrip recentPanel;
    ShellIcons iconCache;
    std::future<ShellIcons> iconJob;
    void requestIcons();
    void finishIcons();
    std::unique_ptr<Canvas> canvas;
    GlyphCache glyphs;
    void prepareGlyphs();
    std::vector<Row> rows;
    std::vector<Hit> hits;
    std::vector<Action> actions, allActions;
    Str menuQuery;
    bool appMenu = false, forceExpanded = false;
    void searchActions();
    void closeActions();
    void reorder(int direction);
    void ring(bool backwards);
    bool available(const Str& id) const;
    int widget = -1;
    Strings cards;
    Values cardValues;
    void updateCards();
    void activateCard(int index);
    Strings options;
    int choice = -1;
    void selectOption(int direction);
    std::vector<ReturnPoint> backStack;
    std::map<HWND, Box> originals;
    std::optional<Item> pendingLayout;
    std::map<HWND, Box> beforeRoom;
    std::set<Str> running;
    std::set<HWND> editors;
    Screen screen = Screen::Home;
    Str query, prompt, notice, preview, previewId, recordId, chat, activeChat, aiResponse;
    Str pendingQuery, fileQuery, sequenceId, selection, lastWindowAction;
    Bitmap bitmap;
    std::function<void(Str)> submit;
    float scale = 1, panelHeight = Theme::height, offset = 0, content = 0;
    int clipFilter = 0, selected = 0, hover = -1, action = -1, actionTop = 0, columns = 9, cycle = 0;
    int originX = 0, originY = 0, anchor = -1, tone = 0, gap = 0;
    bool visible = false, muted = false, caret = true, testing = false, modal = false;
    bool compact = false, widgets = false, light = false, capture = true, typing = false;
    bool hasWidgets() const;
    bool splitView() const;
    bool collapsed() const;
    bool enabled(const Str& key, bool fallback = true);
    float listTop() const;
    float listBottom() const;
    Str placeholder() const;
    Str primary() const;
    const Item* current() const;
    const Rank& rank(const Str& id) const;
    void readSettings();
    void registerKeys();
    void buildCatalog();
    void loadSource();
    void filter();
    void updatePreview();
    void changed();
    void navigate(Screen next, const Str& input = {}, bool remember = true);
    void back();
    void setQuery(const Str& text);
    void select(int index, bool reveal = true);
    void layoutRows();
    void draw();
    void drawList(Canvas& c);
    void drawFooter(Canvas& c);
    void drawMenu(Canvas& c);
    void drawHeader(Canvas& c);
    void drawWidgets(Canvas& c);
    int setupPage = 0, activeChord = 0;
    void setup(int direction);
    void drawSetup(Canvas& c);
    void drawPreview(Canvas& c);
    void resize(bool reposition = false);
    void show();
    void hide(bool restore = true);
    void toggle();
    void tray(bool add);
    void updateTrayTip();
    void report(const Str& message);
    void menu(bool app);
    void choose(int index);
    std::optional<SystemRequest> testSystem;
    void systemAction(SystemRequest request);
    void perform(Item item, bool copy = false, bool plain = false);
    void run(const Str& id);
    void command(const Str& id);
    void preference(Item item);
    void record(const Str& id);
    void archive(bool saving, bool links);
    void bind(int chord);
    void learn(const Item& item);
    void favorite(const Item& item);
    void dialog(Str title, Str initial, std::function<void(Str)> done, bool confirm = false,
                bool secret = false);
    void confirm(Str question, std::function<void()> done);
    void author(Kind kind, Str id = {}, Str title = {}, Str body = {});
    void editor(Kind kind, const Str& id, const Str& title, const Str& body);
    bool saveItem(Kind kind, const Str& id, const Str& title, const Str& body);
    void useTemplate(Item item, Values arguments = {}, bool copy = false);
    void windowAction(int index);
    void saveLayout(bool room);
    void applyLayout(const Item& item, bool retry = false);
    void paste();
    void ask(Str question);
    void startFiles();
    void startScan();
    void scheduleRates(bool force = false);
    void refresh();
    void handleKey(int vk, bool ctrl, bool alt, bool shift);
    void mouse(UINT msg, float x, float y);
    bool desktopTest = false;
    bool startWithoutClipboard = false;
    Str testClipboard;
    bool writeClipboard(const Str& text) {
        if (desktopTest) {
            testClipboard = text;
            return true;
        }
        return copyText(hwnd, text);
    }
    Str readClipboard() const { return desktopTest ? testClipboard : clipboardText(hwnd); }
    void clipboardChanged();
    void dispatch(MSG& msg);
    bool create(bool isolated);
    int start(const Str& argument);
    LRESULT event(UINT msg, WPARAM wp, LPARAM lp);
    bool secretField = false;
    bool consumed(int vk, bool ctrl, bool alt, bool shift);
    int test();
};
Str alarmRemaining(const Str& deadline);
Items dictionary(const Str& term);
Items outlookEvents(time_t now);
Items calendarText(Str input, time_t now);
Items calendarFile(const fs::path& path, time_t now);
int desktopSuite();
constexpr UINT trayEvent = WM_APP + 1, scanEvent = WM_APP + 2, filesEvent = WM_APP + 3, aiEvent = WM_APP + 4,
               ratesEvent = WM_APP + 5, secondEvent = WM_APP + 6, ocrEvent = WM_APP + 7,
               watchEvent = WM_APP + 8, deltaEvent = WM_APP + 9, agendaEvent = WM_APP + 10,
               keywordEvent = WM_APP + 11, dictionaryEvent = WM_APP + 12, mirrorEvent = WM_APP + 13,
               mirrorReady = WM_APP + 14;
constexpr int timerCaret = 1, timerReport = 2, timerFiles = 3, timerClip = 4, timerPaste = 5, timerLayout = 6,
              timerWidgets = 7, timerWatch = 8, timerAgenda = 9, timerDictionary = 10, timerMirror = 11;
constexpr UINT extScanEvent = WM_APP + 15, extFrameEvent = WM_APP + 16, extWatchEvent = WM_APP + 17,
               toolEvent = WM_APP + 18, probeEvent = WM_APP + 19, cloudWatchEvent = WM_APP + 20,
               cloudReadyEvent = WM_APP + 21, updateEvent = WM_APP + 22, calendarWatchEvent = WM_APP + 23,
               iconsEvent = WM_APP + 24, lookReady = WM_APP + 25;
constexpr int timerExt = 12, timerSync = 13, timerUpdate = 14, timerMeeting = 15, timerCalendarReload = 16,
              timerExtSearch = 17, timerGraphics = 18, timerAlarm = 19, timerRestart = 20, timerFade = 21,
              timerCountdown = 22;
constexpr int defaultChord = (MOD_ALT << 8) | VK_SPACE;
}
