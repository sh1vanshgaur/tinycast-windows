#include "core.h"

namespace tc {
void AppCore::rememberQuery() {
    if (!rememberSearches || query.size() > 256 || secretField || widget >= 0) return;
    auto term = trim(query);
    if (term.empty()) return;
    auto it = std::find(recentSearches.begin(), recentSearches.end(), term);
    if (it != recentSearches.end()) recentSearches.erase(it);
    recentSearches.insert(recentSearches.begin(), std::move(term));
    if (recentSearches.size() > 32) recentSearches.pop_back();
}

void AppCore::recall(int step) {
    if (recentSearches.empty() || (historyPosition < 0 && step < 0)) return;
    if (historyPosition < 0) searchDraft = query;
    int index = std::clamp(historyPosition + step, -1, int(recentSearches.size()) - 1);
    setQuery(index < 0 ? searchDraft : recentSearches[index]);
    changed();
    historyPosition = index;
}

Str convertClip(Str input, Conversion mode) {
    if (mode == Conversion::Links) {
        auto folded = lower(input);
        Str result;
        size_t i = 0;
        while ((i = folded.find(L"http", i)) != Str::npos) {
            size_t prefix = folded.compare(i, 8, L"https://") == 0  ? 8
                            : folded.compare(i, 7, L"http://") == 0 ? 7
                                                                    : 0;
            if (!prefix || (i && iswalnum(input[i - 1]))) {
                i += 4;
                continue;
            }
            size_t j = i + prefix;
            int depth = 0;
            for (; j < input.size(); ++j) {
                auto c = input[j];
                if (iswspace(c) || wcschr(L"<>\"'[]", c)) break;
                if (c == L'(') ++depth;
                if (c == L')' && --depth < 0) break;
            }
            auto end = j;
            while (end > i + prefix && wcschr(L".,;:!?", input[end - 1])) --end;
            if (end > i + prefix) {
                if (!result.empty()) result += L"\r\n";
                result.append(input, i, end - i);
            }
            i = j;
        }
        return result;
    }
    if (mode == Conversion::Clean) {
        Str result;
        bool gap = false, newline = false;
        for (auto ch : input) {
            if (iswspace(ch) || ch == 0xa0) {
                gap = true;
                newline |= ch == L'\r' || ch == L'\n';
                continue;
            }
            if (gap && !result.empty()) result += newline ? L"\r\n" : L" ";
            gap = newline = false;
            result.push_back(ch);
        }
        return result;
    }
    bool first = true;
    for (auto& c : input) {
        bool upper = mode == Conversion::Upper || (mode == Conversion::Title && first);
        c = wchar_t(upper ? towupper(c) : towlower(c));
        first = !iswalnum(c) && c != L'\'' && c != L'’';
    }
    return input;
}

void AppCore::transformClip(const Str& id, Conversion mode) {
    auto text = convertClip(history.full(id), mode);
    if (text.empty()) {
        report(tr(mode == Conversion::Links ? L"No links found" : L"No text to paste"));
        return;
    }
    if (writeClipboard(text))
        paste();
    else
        report(tr(L"Clipboard is busy"));
}
}
