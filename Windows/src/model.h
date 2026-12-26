#pragma once
#include <algorithm>
#include <cmath>
#include <ctime>
#include <cwctype>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tc {
using Str = std::wstring;
using View = std::wstring_view;
using Strings = std::vector<Str>;
using Values = std::map<Str, Str>;
using Rates = std::map<Str, double>;

Str trim(View value);
Str lower(Str value);
Str replace(Str text, View from, View to);
Strings split(View s, wchar_t delimiter);
int integer(const Str& value, int fallback = 0);
int fuzzy(View query, View candidate);
bool nextToken(View source, size_t& begin, size_t& end);
Str expand(View source, const std::function<std::optional<Str>(const Str&)>& resolve,
           const std::function<Str(const Str&)>& encode, bool url);

enum class Kind {
    App,
    Command,
    System,
    Setting,
    Window,
    Switch,
    Menu,
    Link,
    Snippet,
    Script,
    File,
    Text,
    Image,
    FileClip,
    Emoji,
    Note,
    Calculation,
    Color,
    History,
    Fallback,
    Option,
    Action,
    Layout,
    Room,
    Chat,
    Event,
    QuickAction,
    Definition,
    Extension,
    ExtensionRow,
    Folder,
    Timer,
    Alarm,
    Utility,
    WebSearch,
    RunningApp
};

struct Countdown {
    int seconds;
    Str label;
};
std::optional<Countdown> countdown(View text);
enum class Conversion { Upper, Lower, Title, Clean, Links };
Str convertClip(Str input, Conversion mode);
bool nearWord(View query, View name);
struct AppIdentity {
    Str path, appId;
};
struct Item {
    Kind kind;
    Str id, title, value, detail, keywords;
    Str name, terms;
    std::vector<unsigned char> shellId;
    std::shared_ptr<const AppIdentity> identity;
    bool canElevate() const;
    int icon = 0;
    unsigned tint = 0;
    Item(Kind kind, Str id, Str title, Str value = {}, Str detail = {}, Str keywords = {}, int icon = 0,
         unsigned tint = 0);
    int match(View query, View alias = {}) const;
    bool isUtility() const { return kind == Kind::Utility || kind == Kind::WebSearch; }
    bool isPath() const { return kind == Kind::File || kind == Kind::Folder; }
};
using Items = std::vector<Item>;

struct Rank {
    int favorite = 0, count = 0, chord = 0;
    bool hidden = false;
    Str alias;
    long long last = 0;
};

struct Result {
    Str text, unit;
    Str currencyFrom{}, sourceAmount{};
};
struct CurrencyLabel {
    Str amount, name;
};
CurrencyLabel currencyLabel(Str number, const Str& iso, const std::string& language);
std::optional<Result> money(const Str& query, const Rates& rates, const Str& home);
std::optional<Result> evaluate(Str query, const Rates& rates, std::time_t now, const Str& home = {});
std::optional<unsigned> color(Str text);
Str colorText(unsigned rgb);
struct Box {
    int x, y, w, h;
};
Box placement(int command, Box before, Box work, int gap, int cycle);
extern const wchar_t* const windowNames[39];
}
