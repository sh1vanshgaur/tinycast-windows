#include "model.h"
#include <climits>
#include <utility>

namespace tc {
Str trim(View v) {
    auto start = v.find_first_not_of(L" \t\r\n");
    if (start == View::npos) return {};
    return Str(v.substr(start, v.find_last_not_of(L" \t\r\n") - start + 1));
}

Str lower(Str v) {
    for (auto& c : v) c = static_cast<wchar_t>(towlower(c));
    return v;
}

Str replace(Str s, View from, View to) {
    if (from.empty()) return s;
    auto pos = s.find(from);
    if (pos == Str::npos) return s;
    Str result;
    result.reserve(s.size());
    size_t start = 0;
    do {
        result.append(s, start, pos - start);
        result.append(to);
        start = pos + from.size();
        pos = s.find(from, start);
    } while (pos != Str::npos);
    result.append(s, start);
    return result;
}

Strings split(View s, wchar_t delimiter) {
    Strings parts;
    for (;;) {
        auto pos = s.find(delimiter);
        parts.emplace_back(s.substr(0, pos));
        if (pos == View::npos) break;
        s.remove_prefix(pos + 1);
    }
    return parts;
}

int integer(const Str& s, int fallback) {
    wchar_t* end = nullptr;
    long v = wcstol(s.c_str(), &end, 10);
    return end != s.c_str() && !*end && v > INT_MIN && v < INT_MAX ? int(v) : fallback;
}

bool nearWord(View q, View name) {
    if (q.size() < 4 || q.size() > 48 || q.find(L' ') != View::npos) return false;
    while (!name.empty()) {
        auto end = name.find_first_of(L" -_().");
        auto word = name.substr(0, end);
        if (!word.empty() && word.size() <= q.size() + 1 && q.size() <= word.size() + 1) {
            size_t i = 0;
            while (i < std::min(word.size(), q.size()) && q[i] == word[i]) ++i;
            if (word.size() != q.size()) {
                if (word.substr(i + (word.size() > q.size())) == q.substr(i + (q.size() > word.size())))
                    return true;
            } else if (i < q.size()) {
                if (word.substr(i + 1) == q.substr(i + 1)) return true;
                if (i + 1 < q.size() && q[i] == word[i + 1] && q[i + 1] == word[i] &&
                    word.substr(i + 2) == q.substr(i + 2))
                    return true;
            }
        }
        if (end == View::npos) break;
        name.remove_prefix(end + 1);
    }
    return false;
}

int fuzzy(View q, View c) {
    if (q.empty() || c == q) return 100000;
    if (q.size() > c.size()) return -1;
    auto pos = c.find(q);
    if (pos != View::npos) {
        int base = pos == 0 ? 90000 : !iswalnum(c[pos - 1]) ? 80000 : 70000;
        return base - int(std::min<size_t>(c.size(), 9000));
    }
    int score = 0, run = 0;
    size_t qi = 0, prev = View::npos - 1;
    for (size_t i = 0; i < c.size(); ++i) {
        if (c[i] != q[qi]) continue;
        run = i == prev + 1 ? std::min(run + 1, 100) : 0;
        score = std::min(60000, score + 1 + 3 * run + (!i ? 12 : !iswalnum(c[i - 1]) ? 8 : 0));
        if (++qi == q.size()) return score;
        prev = i;
    }
    return -1;
}

Item::Item(Kind type, Str key, Str label, Str payload, Str sub, Str keys, int symbol, unsigned rgb)
    : kind(type), id(std::move(key)), title(std::move(label)), value(std::move(payload)),
      detail(std::move(sub)), keywords(std::move(keys)), name(lower(title)), terms(lower(keywords)),
      icon(symbol), tint(rgb) {}

int Item::match(View q, View alias) const {
    if (!alias.empty() && q == alias) return 110000;
    int score = fuzzy(q, name);
    if (!alias.empty()) score = std::max(score, fuzzy(q, alias));
    if (score < 70000 && !terms.empty() && terms.find(q) != View::npos) score = std::max(score, 62000);
    if (score >= 62000 || q.size() > 128 || q.find(L' ') == View::npos) return score;

    // Match complete query words across a title and its synonyms, in either order.
    int words = 68000;
    while (!q.empty()) {
        auto end = q.find(L' ');
        auto word = q.substr(0, end);
        if (!word.empty()) {
            auto pos = name.find(word);
            if (pos == Str::npos) {
                if (terms.find(word) == Str::npos) return score;
                words -= 1000;
            } else if (pos && iswalnum(name[pos - 1]))
                words -= 100;
        }
        if (end == View::npos) break;
        q.remove_prefix(end + 1);
    }
    return std::max(score, words - int(std::min<size_t>(name.size(), 99)));
}

bool nextToken(View source, size_t& begin, size_t& end) {
    begin = source.find(L'{');
    end = source.find(L'}', begin);
    return end != View::npos;
}

Str expand(View source, const std::function<std::optional<Str>(const Str&)>& resolve,
           const std::function<Str(const Str&)>& encode, bool url) {
    constexpr size_t limit = 2 * 1024 * 1024;
    Str out;
    while (!source.empty()) {
        size_t begin, end;
        if (!nextToken(source, begin, end)) {
            out += source;
            break;
        }
        out += source.substr(0, begin);
        auto parts = split(source.substr(begin + 1, end - begin - 1), L'|');
        auto value = resolve(trim(parts.front()));
        bool raw = !url;
        for (size_t i = 1; value && i < parts.size(); ++i) {
            if (value->size() > limit) return {};
            auto op = trim(parts[i]);
            if (op == L"trim")
                *value = trim(*value);
            else if (op == L"uppercase") {
                for (auto& c : *value) c = static_cast<wchar_t>(towupper(c));
            } else if (op == L"lowercase")
                *value = lower(*value);
            else if (op == L"percent-encode")
                *value = encode(*value);
            else if (op == L"raw")
                raw = true;
            else if (op == L"json-stringify") {
                *value = replace(
                    replace(replace(replace(replace(*value, L"\\", L"\\\\"), L"\"", L"\\\""), L"\n", L"\\n"),
                            L"\r", L"\\r"),
                    L"\t", L"\\t");
            } else
                value.reset();
        }
        if (value && value->size() > limit) return {};
        if (value)
            out += raw ? *value : encode(*value);
        else
            out += source.substr(begin, end - begin + 1);
        if (out.size() > limit) return {};
        source.remove_prefix(end + 1);
    }
    return out.size() <= limit ? std::move(out) : Str{};
}

const wchar_t* const windowNames[39] = {L"Left Half",
                                        L"Right Half",
                                        L"Top Half",
                                        L"Bottom Half",
                                        L"Top Left Quarter",
                                        L"Top Right Quarter",
                                        L"Bottom Left Quarter",
                                        L"Bottom Right Quarter",
                                        L"First Three Fourths",
                                        L"Last Three Fourths",
                                        L"First Third",
                                        L"Center Third",
                                        L"Last Third",
                                        L"First Two Thirds",
                                        L"Last Two Thirds",
                                        L"Maximize",
                                        L"Almost Maximize",
                                        L"Reasonable Size",
                                        L"Maximize Height",
                                        L"Maximize Width",
                                        L"Center",
                                        L"Center Half",
                                        L"Center Two Thirds",
                                        L"Make Larger",
                                        L"Make Smaller",
                                        L"Restore Window",
                                        L"Move Left",
                                        L"Move Right",
                                        L"Move Up",
                                        L"Move Down",
                                        L"Move to Left Edge",
                                        L"Move to Right Edge",
                                        L"Move to Top Edge",
                                        L"Move to Bottom Edge",
                                        L"Move to Next Display",
                                        L"Move to Previous Display",
                                        L"Toggle Fullscreen",
                                        L"Switch to Previous Desktop",
                                        L"Switch to Next Desktop"};

Box placement(int cmd, Box b, Box a, int gap, int cycle) {
    int x = b.x, y = b.y, w = std::min(b.w, a.w), h = std::min(b.h, a.h);
    int dx = a.w / 20, dy = a.h / 20;
    int den = cycle == 0 ? 2 : 3, num = cycle == 1 ? 2 : 1;
    auto tile = [&](int left, int top, int right, int bottom, int columns, int rows) {
        x = a.x + left * (a.w - gap) / columns + gap;
        y = a.y + top * (a.h - gap) / rows + gap;
        w = a.x + right * (a.w - gap) / columns - x;
        h = a.y + bottom * (a.h - gap) / rows - y;
    };
    switch (cmd) {
    case 0:
        tile(0, 0, num, 1, den, 1);
        break;
    case 1:
        tile(den - num, 0, den, 1, den, 1);
        break;
    case 2:
        tile(0, 0, 1, num, 1, den);
        break;
    case 3:
        tile(0, den - num, 1, den, 1, den);
        break;
    case 4:
    case 5:
    case 6:
    case 7:
        tile(cmd % 2, (cmd - 4) / 2, cmd % 2 + 1, (cmd - 4) / 2 + 1, 2, 2);
        break;
    case 8:
        tile(0, 0, 3, 1, 4, 1);
        break;
    case 9:
        tile(1, 0, 4, 1, 4, 1);
        break;
    case 10:
    case 11:
    case 12:
        tile(cmd - 10, 0, cmd - 9, 1, 3, 1);
        break;
    case 13:
    case 14:
        tile(cmd - 13, 0, cmd - 11, 1, 3, 1);
        break;
    case 15:
        tile(0, 0, 1, 1, 1, 1);
        break;
    case 16:
        tile(1, 1, 19, 19, 20, 20);
        break;
    case 17:
        tile(1, 1, 5, 5, 6, 6);
        break;
    case 18:
        y = a.y + gap;
        h = a.h - 2 * gap;
        break;
    case 19:
        x = a.x + gap;
        w = a.w - 2 * gap;
        break;
    case 20:
        x = a.x + (a.w - w) / 2;
        y = a.y + (a.h - h) / 2;
        break;
    case 21:
        tile(den - num, 0, den + num, 1, 2 * den, 1);
        break;
    case 22:
        tile(1, 0, 5, 1, 6, 1);
        break;
    case 23:
    case 24: {
        int k = cmd == 23 ? 1 : -1;
        x -= k * dx / 2;
        y -= k * dy / 2;
        w += k * dx;
        h += k * dy;
        break;
    }
    case 26:
        x -= dx;
        break;
    case 27:
        x += dx;
        break;
    case 28:
        y -= dy;
        break;
    case 29:
        y += dy;
        break;
    case 30:
        x = a.x + gap;
        break;
    case 31:
        x = a.x + a.w - w - gap;
        break;
    case 32:
        y = a.y + gap;
        break;
    case 33:
        y = a.y + a.h - h - gap;
        break;
    default:
        break;
    }
    w = std::clamp(w, 1, a.w);
    h = std::clamp(h, 1, a.h);
    return {std::clamp(x, a.x, a.x + a.w - w), std::clamp(y, a.y, a.y + a.h - h), w, h};
}
}
