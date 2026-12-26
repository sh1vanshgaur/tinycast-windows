#include "core.h"
#include <sstream>

namespace tc {
namespace {
// WordNet's index is sorted by ASCII lemma. Map one part of speech at a time
// and follow only its matching byte offsets. No resident vocabulary cache.
struct DictionaryFile {
    HANDLE file = INVALID_HANDLE_VALUE, section = nullptr;
    std::string_view bytes;
    explicit DictionaryFile(const fs::path& path) {
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        LARGE_INTEGER length{};
        if (!GetFileSizeEx(file, &length) || length.QuadPart < 1 || length.QuadPart > 32 * 1024 * 1024)
            return;
        section = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!section) return;
        auto p = static_cast<const char*>(MapViewOfFile(section, FILE_MAP_READ, 0, 0, 0));
        if (p) bytes = {p, size_t(length.QuadPart)};
    }
    ~DictionaryFile() {
        if (!bytes.empty()) UnmapViewOfFile(bytes.data());
        if (section) CloseHandle(section);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    std::string_view line(size_t offset) const {
        if (offset >= bytes.size()) return {};
        auto rest = bytes.substr(offset, 16384);
        return rest.substr(0, rest.find('\n'));
    }
    std::string_view match(std::string_view key) const {
        size_t start = 0, end = bytes.size();
        while (start < end) {
            auto middle = start + (end - start) / 2;
            auto offset = bytes.rfind('\n', middle) + 1;
            if (offset > middle) offset = bytes.rfind('\n', middle - 1) + 1;
            auto row = line(offset);
            if (row.empty()) break;
            auto name = row.substr(0, row.find(' '));
            if (name == key) return row;
            if (name < key)
                start = offset + row.size() + 1;
            else
                end = offset;
        }
        return {};
    }
};
}
Items dictionary(const Str& term) {
    Items out;
    if (term.empty() || term.size() > 128) return out;
    auto key = utf8(replace(lower(trim(term)), L" ", L"_"));
    auto folder = executable().parent_path() / L"Dictionary";
    for (auto& pos :
         Values{{L"noun", L"Noun"}, {L"verb", L"Verb"}, {L"adj", L"Adjective"}, {L"adv", L"Adverb"}}) {
        DictionaryFile index(folder / (L"index." + pos.first));
        auto row = index.match(key);
        if (row.empty()) continue;
        std::istringstream words{std::string(row)};
        std::string skip;
        int count = 0, pointers = 0;
        if (!(words >> skip >> skip >> count >> pointers) || pointers < 0 || pointers > 100 || count < 1)
            continue;
        for (int i = 0; i < pointers + 2; ++i) words >> skip;
        DictionaryFile data(folder / (L"data." + pos.first));
        for (int i = 0; i < std::min(count, 40); ++i) {
            size_t offset;
            if (!(words >> offset)) break;
            auto line = data.line(offset);
            auto splitAt = line.find('|');
            if (splitAt == std::string_view::npos) continue;
            auto gloss = trim(wide(line.substr(splitAt + 1)));
            auto title = term + L"  ·  " + to_wstring(i + 1);
            out.emplace_back(Kind::Definition, pos.first + L":" + to_wstring(offset), title, gloss,
                             pos.second, L"", 0xe82d, Theme::gold);
        }
    }
    return out;
}
void AppCore::define() {
    if (!visible || screen != Screen::Dictionary || definitionJob.valid()) return;
    lookup = lower(trim(query));
    if (lookup.empty()) return;
    definitionJob = std::async(std::launch::async, [w = hwnd, term = lookup] {
        auto result = dictionary(term);
        PostMessageW(w, dictionaryEvent, 0, 0);
        return result;
    });
}
}
