#include "core.h"

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <map>
#include <set>
#include <unordered_map>

namespace {

struct Token {
    size_t begin;
    size_t end;
    int id;
};
using Tokens = std::vector<Token>;

struct Span {
    size_t begin;
    size_t end;
};
using Spans = std::vector<Span>;

struct Block {
    std::vector<size_t> pos;  // Start of the block in each name.
    size_t len = 0;
};

bool IsLetter(wchar_t c) { return IsWordChar(c) && !(c >= L'0' && c <= L'9'); }
bool IsHighSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }

class Matcher {
public:
    Matcher(const std::vector<std::wstring>& names, bool byCharacters)
        : names_(names), chars_(byCharacters) {
        std::unordered_map<std::wstring, int> ids;
        for (const auto& name : names) {
            Tokens tokens;
            for (size_t i = 0; i < name.size();) {
                size_t e = i + 1;
                if (IsHighSurrogate(name[i]) && e < name.size()) ++e;
                if (!chars_ && IsWordChar(name[i]))
                    while (e < name.size() && IsWordChar(name[e])) ++e;
                int id = ids.emplace(name.substr(i, e - i), (int)ids.size()).first->second;
                tokens.push_back({i, e, id});
                i = e;
            }
            tokens_.push_back(std::move(tokens));
        }
    }

    size_t Count(size_t file) const { return tokens_[file].size(); }

    // Number of tokens that lie before the given character offset.
    size_t TokenAt(size_t file, size_t offset) const {
        size_t n = 0;
        while (n < tokens_[file].size() && tokens_[file][n].begin < offset) ++n;
        return n;
    }

    // Emits the pattern of a name part: common start, common end, then the best inner blocks.
    void MatchPart(Spans spans, Pattern& out) const {
        Block head{Starts(spans), 0};
        while (SameToken(spans, head.len, false)) ++head.len;
        Trim(head);
        // Trimming may only shorten the head, never move its start.
        if (head.pos != Starts(spans)) head = Block{Starts(spans), 0};
        for (auto& s : spans) s.begin += head.len;

        size_t tailLen = 0;
        while (SameToken(spans, tailLen, true)) ++tailLen;
        Block tail;
        tail.len = tailLen;
        for (const auto& s : spans) tail.pos.push_back(s.end - tailLen);
        Trim(tail);
        if (tail.len)
            for (size_t f = 0; f < spans.size(); ++f) spans[f].end = tail.pos[f];

        if (head.len) Emit(head, out);
        MatchInner(spans, out);
        if (tail.len) Emit(tail, out);
    }

private:
    static std::vector<size_t> Starts(const Spans& spans) {
        std::vector<size_t> r;
        for (const auto& s : spans) r.push_back(s.begin);
        return r;
    }

    bool SameToken(const Spans& spans, size_t k, bool fromEnd) const {
        int id = -1;
        for (size_t f = 0; f < spans.size(); ++f) {
            if (spans[f].begin + k >= spans[f].end) return false;
            int t = tokens_[f][fromEnd ? spans[f].end - 1 - k : spans[f].begin + k].id;
            if (f == 0) id = t;
            else if (t != id) return false;
        }
        return true;
    }

    // In character mode, drops one or two letters cut out of the middle of a longer word.
    void Trim(Block& b) const {
        if (!chars_ || !b.len) return;
        const size_t first = b.pos[0];
        auto letter = [&](size_t file, size_t tok) {
            return IsLetter(names_[file][tokens_[file][tok].begin]);
        };
        size_t run = 0;
        while (run < b.len && letter(0, first + run)) ++run;
        if (run && run < 3) {
            bool cut = false;
            for (size_t f = 0; f < b.pos.size(); ++f) {
                size_t end = b.pos[f] + run;
                cut |= b.pos[f] > 0 && letter(f, b.pos[f] - 1);
                cut |= run == b.len && end < tokens_[f].size() && letter(f, end);
            }
            if (cut) {
                for (auto& p : b.pos) p += run;
                b.len -= run;
            }
        }
        run = 0;
        while (run < b.len && letter(0, b.pos[0] + b.len - 1 - run)) ++run;
        if (run && run < 3 && run < b.len) {
            bool cut = false;
            for (size_t f = 0; f < b.pos.size(); ++f) {
                size_t end = b.pos[f] + b.len;
                cut |= end < tokens_[f].size() && letter(f, end);
            }
            if (cut) b.len -= run;
        }
    }

    // Finds tokens [i, j) of the first name inside every other span.
    bool Locate(const Spans& spans, size_t i, size_t j, std::vector<size_t>& pos) const {
        auto same = [](const Token& a, const Token& b) { return a.id == b.id; };
        const auto a = tokens_[0].begin() + i, b = tokens_[0].begin() + j;
        pos.assign(1, i);
        for (size_t f = 1; f < spans.size(); ++f) {
            auto s = tokens_[f].begin() + spans[f].begin, e = tokens_[f].begin() + spans[f].end;
            auto hit = std::search(s, e, a, b, same);
            if (hit == e) return false;
            pos.push_back(hit - tokens_[f].begin());
        }
        return true;
    }

    size_t Score(const Block& b) const {
        size_t score = 0;
        for (size_t k = 0; k < b.len; ++k) {
            const Token& t = tokens_[0][b.pos[0] + k];
            score += (t.end - t.begin) * (IsWordChar(names_[0][t.begin]) ? 4 : 1);
        }
        return score;
    }

    void MatchInner(const Spans& spans, Pattern& out) const {
        bool anyText = false, allText = true;
        for (const auto& s : spans) (s.begin < s.end ? anyText : allText) = s.begin < s.end;
        if (!anyText) return;

        Block best;
        size_t bestScore = 0;
        if (allText) {
            // The end of the longest shared run never moves back as its start moves forward.
            size_t j = spans[0].begin;
            std::vector<size_t> pos, longest;
            for (size_t i = spans[0].begin; i < spans[0].end; ++i) {
                j = std::max(j, i);
                bool grown = false;
                while (j < spans[0].end && Locate(spans, i, j + 1, pos)) {
                    ++j;
                    longest = pos;
                    grown = true;
                }
                if (!grown || j == i) continue;
                Block b{longest, j - i};
                Trim(b);
                size_t score = Score(b);
                if (score > bestScore) {
                    bestScore = score;
                    best = std::move(b);
                }
            }
        }
        if (!bestScore) {
            EmitWildcard(spans, out);
            return;
        }
        Spans left = spans, right = spans;
        for (size_t f = 0; f < spans.size(); ++f) {
            left[f].end = best.pos[f];
            right[f].begin = best.pos[f] + best.len;
        }
        MatchInner(left, out);
        Emit(best, out);
        MatchInner(right, out);
    }

    void Emit(const Block& b, Pattern& out) const {
        const Tokens& t = tokens_[0];
        for (size_t c = t[b.pos[0]].begin; c < t[b.pos[0] + b.len - 1].end; ++c)
            out.cells.push_back({names_[0][c], -1});
    }

    void EmitWildcard(const Spans& spans, Pattern& out) const {
        // Two neighbouring wildcards are merged into one.
        const bool merge = !out.cells.empty() && out.cells.back().wild >= 0;
        if (!merge) out.cells.push_back({0, (int)out.values[0].size()});
        for (size_t f = 0; f < spans.size(); ++f) {
            std::wstring text;
            if (spans[f].begin < spans[f].end) {
                size_t from = tokens_[f][spans[f].begin].begin;
                text = names_[f].substr(from, tokens_[f][spans[f].end - 1].end - from);
            }
            if (merge) out.values[f].back() += text;
            else out.values[f].push_back(text);
        }
    }

    const std::vector<std::wstring>& names_;
    bool chars_;
    std::vector<Tokens> tokens_;
};

std::wstring Key(const std::wstring& dir, const std::wstring& name) {
    return FoldCase(dir + L"\\" + name);
}

// Reports names used by files that are not part of the current selection.
class Occupied {
public:
    Occupied(const std::vector<Entry>& items, const ExistsFn& exists) : exists_(exists) {
        for (const auto& it : items) selected_.insert(Key(it.dir, it.name));
    }
    bool operator()(const std::wstring& dir, const std::wstring& name) const {
        return !selected_.count(Key(dir, name)) && exists_(dir, name);
    }

private:
    const ExistsFn& exists_;
    std::set<std::wstring> selected_;
};

}  // namespace

bool IsForbiddenChar(wchar_t c) { return c < 32 || wcschr(L"\\/:*?\"<>|", c) != nullptr; }

bool IsWordChar(wchar_t c) {
    if (c < 0x80)
        return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
    return c >= 0xC0 && !(c >= 0x2000 && c <= 0x206F) && !(c >= 0x3000 && c <= 0x3003);
}

std::wstring FoldCase(std::wstring s) {
    if (!s.empty()) CharUpperBuffW(&s[0], (DWORD)s.size());
    return s;
}

size_t ExtensionOffset(const std::wstring& name, bool folder) {
    size_t dot = name.rfind(L'.');
    return folder || dot == std::wstring::npos || dot == 0 ? name.size() : dot;
}

Pattern BuildPattern(const std::vector<std::wstring>& names, const std::vector<bool>& folders,
                     bool byCharacters) {
    Pattern out;
    out.values.resize(names.size());
    if (names.empty()) return out;
    Matcher matcher(names, byCharacters);
    Spans stems, extensions;
    for (size_t f = 0; f < names.size(); ++f) {
        size_t split = matcher.TokenAt(f, ExtensionOffset(names[f], folders[f]));
        stems.push_back({0, split});
        extensions.push_back({split, matcher.Count(f)});
    }
    matcher.MatchPart(stems, out);
    matcher.MatchPart(extensions, out);
    return out;
}

std::wstring ApplyPattern(const Cells& cells, const std::vector<std::wstring>& values) {
    std::wstring s;
    for (const Cell& c : cells) {
        if (c.wild < 0) s += c.ch;
        else s += values[c.wild];
    }
    return s;
}

NameError CheckName(const std::wstring& name) {
    if (name.empty()) return NameError::Empty;
    if (std::any_of(name.begin(), name.end(), IsForbiddenChar)) return NameError::BadChar;
    if (name.back() == L'.' || name.back() == L' ') return NameError::BadEnd;
    if (name.size() > 255) return NameError::TooLong;
    std::wstring base = FoldCase(name.substr(0, name.find(L'.')));
    while (!base.empty() && base.back() == L' ') base.pop_back();
    if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL") return NameError::Reserved;
    if (base.size() == 4 && (base.substr(0, 3) == L"COM" || base.substr(0, 3) == L"LPT") &&
        base[3] >= L'1' && base[3] <= L'9')
        return NameError::Reserved;
    return NameError::None;
}

std::vector<size_t> FindConflicts(const std::vector<Entry>& items,
                                  const std::vector<std::wstring>& newNames,
                                  const ExistsFn& exists) {
    Occupied occupied(items, exists);
    std::map<std::wstring, int> uses;
    for (size_t i = 0; i < items.size(); ++i) ++uses[Key(items[i].dir, newNames[i])];
    std::vector<size_t> result;
    for (size_t i = 0; i < items.size(); ++i)
        if (uses[Key(items[i].dir, newNames[i])] > 1 || occupied(items[i].dir, newNames[i]))
            result.push_back(i);
    return result;
}

void NumberConflicts(const std::vector<Entry>& items, const std::vector<size_t>& conflicts,
                     std::vector<std::wstring>& newNames, const ExistsFn& exists) {
    Occupied occupied(items, exists);
    std::set<size_t> open(conflicts.begin(), conflicts.end());
    std::set<std::wstring> used;
    for (size_t i = 0; i < items.size(); ++i)
        if (!open.count(i)) used.insert(Key(items[i].dir, newNames[i]));
    std::map<std::wstring, int> next;
    for (size_t i : conflicts) {
        const std::wstring name = newNames[i];
        const size_t split = ExtensionOffset(name, items[i].folder);
        int& n = next[Key(items[i].dir, name)];
        std::wstring candidate;
        do {
            wchar_t number[16];
            swprintf(number, 16, L".%04d", ++n);
            candidate = name.substr(0, split) + number + name.substr(split);
        } while (used.count(Key(items[i].dir, candidate)) || occupied(items[i].dir, candidate));
        used.insert(Key(items[i].dir, candidate));
        newNames[i] = candidate;
    }
}

RenamePlan PlanRenames(const std::vector<Entry>& items, const std::vector<std::wstring>& newNames) {
    enum State { Idle, Pending, InPath, Done };
    std::vector<State> state(items.size(), Idle);
    std::map<std::wstring, size_t> holder;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].name == newNames[i]) continue;
        state[i] = Pending;
        holder[Key(items[i].dir, items[i].name)] = i;
    }
    RenamePlan plan;
    for (size_t start = 0; start < items.size(); ++start) {
        if (state[start] != Pending) continue;
        // Follow the items that must give up their name before this one can take it.
        std::vector<size_t> path;
        std::map<size_t, std::wstring> parked;
        for (size_t cur = start;;) {
            state[cur] = InPath;
            path.push_back(cur);
            auto it = holder.find(Key(items[cur].dir, newNames[cur]));
            if (it == holder.end() || it->second == cur || state[it->second] == Done) break;
            if (state[it->second] == InPath) {
                const size_t i = it->second;
                std::wstring temp = L"~rename-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                    std::to_wstring(i) + L".tmp";
                plan.park.push_back({i, items[i].name, temp});
                parked[i] = temp;
                break;
            }
            cur = it->second;
        }
        for (auto it = path.rbegin(); it != path.rend(); ++it) {
            auto p = parked.find(*it);
            plan.steps.push_back(
                {*it, p == parked.end() ? items[*it].name : p->second, newNames[*it]});
            state[*it] = Done;
        }
    }
    return plan;
}
