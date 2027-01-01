#include <cstdio>
#include <map>
#include <set>

#include "../src/blocks.h"
#include "../src/core.h"
#include "../src/release.h"

static int failures = 0;

static void Expect(const char* what, const std::wstring& got, const std::wstring& want) {
    if (got == want) return;
    ++failures;
    printf("FAIL %s: got '%ls', want '%ls'\n", what, got.c_str(), want.c_str());
}

static std::wstring Show(const Cells& cells) {
    std::wstring s;
    for (auto& c : cells) s += c.wild < 0 ? c.ch : L'%';
    return s;
}

static Pattern Build(const std::vector<std::wstring>& names, bool chars) {
    Pattern p = BuildPattern(names, std::vector<bool>(names.size()), chars);
    for (size_t i = 0; i < names.size(); ++i)
        Expect("round trip", ApplyPattern(p.cells, p.values[i]), names[i]);
    return p;
}

static void Check(const std::vector<std::wstring>& names, const std::wstring& words,
                  const std::wstring& chars) {
    Expect("words", Show(Build(names, false).cells), words);
    Expect("chars", Show(Build(names, true).cells), chars);
}

static void Rename(const std::vector<std::wstring>& from, const std::vector<std::wstring>& to,
                   size_t parks) {
    std::vector<Entry> items;
    std::map<std::wstring, size_t> disk;
    for (auto& n : from) {
        disk[FoldCase(n)] = items.size();
        items.push_back({L"C:\\d", n, false});
    }
    RenamePlan plan = PlanRenames(items, to);
    if (plan.park.size() != parks) { ++failures; printf("FAIL park count %d\n", (int)plan.park.size()); }
    auto run = [&](const std::vector<RenameStep>& steps) {
        for (auto& s : steps) {
            if (!disk.count(FoldCase(s.from)) || disk[FoldCase(s.from)] != s.index) {
                ++failures; printf("FAIL missing source %ls\n", s.from.c_str());
            }
            disk.erase(FoldCase(s.from));
            if (!disk.emplace(FoldCase(s.to), s.index).second) {
                ++failures; printf("FAIL overwrite %ls\n", s.to.c_str());
            }
        }
    };
    run(plan.park);
    run(plan.steps);
    for (size_t i = 0; i < to.size(); ++i)
        if (disk.at(FoldCase(to[i])) != i) { ++failures; printf("FAIL final %ls\n", to[i].c_str()); }
}

int main() {
    const std::vector<std::wstring> robo = {L"T_ROBO_Ironhide_baseColor.tga",
                                            L"T_CHARACTER_Ironhide_normal.tga"};
    Check(robo, L"T_%_Ironhide_%.tga", L"T_%_Ironhide_%.tga");
    Check({L"IMG_001.jpg", L"IMG_002.jpg", L"IMG_013.jpg"}, L"IMG_%.jpg", L"IMG_0%.jpg");
    Check({L"IMG_001.jpg", L"IMG_002.jpg"}, L"IMG_%.jpg", L"IMG_00%.jpg");
    Check({L"T_metal.png", L"T_normal.png"}, L"T_%.png", L"T_%.png");
    Check({L"baseColor.png", L"altColor.png"}, L"%.png", L"%Color.png");
    Check({L"T_A_B_Hero.png", L"T_C_Hero.png"}, L"T_%_Hero.png", L"T_%_Hero.png");
    Check({L"a.png", L"a.tga"}, L"a.%", L"a.%");
    Check({L"one.png", L"two.tga"}, L"%.%", L"%.%");
    Check({L"readme", L"readme.txt"}, L"readme%", L"readme%");
    Check({L"cat", L"dog.txt"}, L"%", L"%");
    Check({L"same.txt"}, L"same.txt", L"same.txt");
    Check({L"report.txt", L"report - Copy.txt"}, L"report%.txt", L"report%.txt");
    Check({L"100%_a.txt", L"100%_b.txt"}, L"100%_%.txt", L"100%_%.txt");
    Check({L"IMG_1.jpg", L"IMG_1_1.jpg"}, L"IMG_1%.jpg", L"IMG_1%.jpg");
    Check({L"\x0444\x043E\x0442\x043E 1.jpg", L"\x0444\x043E\x0442\x043E 2.jpg"},
          L"\x0444\x043E\x0442\x043E %.jpg", L"\x0444\x043E\x0442\x043E %.jpg");
    Check({L"\xD83D\xDE00.png", L"\xD83D\xDE01.png"}, L"%.png", L"%.png");

    // The scenario from the original request.
    Pattern p = Build(robo, false);
    Cells edited = p.cells;
    size_t at = Show(edited).find(L"Ironhide") + 4;
    edited.insert(edited.begin() + at, Cell{L'5', -1});
    Expect("edit 0", ApplyPattern(edited, p.values[0]), L"T_ROBO_Iron5hide_baseColor.tga");
    Expect("edit 1", ApplyPattern(edited, p.values[1]), L"T_CHARACTER_Iron5hide_normal.tga");

    // Conflicts and numbering.
    std::set<std::wstring> disk = {L"a.txt", L"b.txt", L"c.txt", L"x.0002.txt"};
    ExistsFn exists = [&](const std::wstring&, const std::wstring& n) {
        for (auto& d : disk)
            if (FoldCase(d) == FoldCase(n)) return true;
        return false;
    };
    std::vector<Entry> items = {{L"C:\\d", L"a.txt"}, {L"C:\\d", L"b.txt"}};
    std::vector<std::wstring> names = {L"x.txt", L"X.txt"};
    auto conflicts = FindConflicts(items, names, exists);
    if (conflicts.size() != 2) { ++failures; puts("FAIL conflicts"); }
    NumberConflicts(items, conflicts, names, exists);
    Expect("number 1", names[0], L"x.0001.txt");
    Expect("number 2", names[1], L"X.0003.txt");
    names = {L"b.txt", L"c.txt"};
    conflicts = FindConflicts(items, names, exists);
    if (conflicts != std::vector<size_t>{1}) { ++failures; puts("FAIL existing file conflict"); }
    std::vector<Entry> apart = {{L"C:\\d", L"a.txt"}, {L"C:\\e", L"a.txt"}};
    if (!FindConflicts(apart, {L"q.txt", L"q.txt"}, exists).empty()) { ++failures; puts("FAIL folders"); }

    if (CheckName(L"") != NameError::Empty || CheckName(L"a.") != NameError::BadEnd ||
        CheckName(L"nul.txt") != NameError::Reserved || CheckName(L"a:b") != NameError::BadChar ||
        CheckName(std::wstring(256, L'a')) != NameError::TooLong ||
        CheckName(L"ok.txt") != NameError::None) { ++failures; puts("FAIL CheckName"); }

    Rename({L"a", L"aa", L"aaa"}, {L"aa", L"aaa", L"aaaa"}, 0);
    Rename({L"a", L"b", L"c"}, {L"b", L"c", L"a"}, 1);
    Rename({L"a", L"b"}, {L"A", L"b"}, 0);

    // Blocks.
    auto join = [](const std::wstring& name, bool folder) {
        std::wstring s;
        for (auto& b : SplitBlocks(name, folder)) s += b + L"|";
        return s;
    };
    Expect("blocks", join(L"T_dogMale_baseColor.tga", false), L"T|dog|Male|base|Color|");
    Expect("blocks 2", join(L"HTMLFile_4K-LOD2 v3.0", true), L"HTML|File|4K|LOD2|v3|0|");
    std::vector<Entry> pets = {{L"", L"T_dog_base.tga"}, {L"", L"T_Dog_normal.tga"}, {L"", L"T_cat_base.tga"},
                               {L"", L"T_cat_normal_cat.tga"}};
    auto blocks = CollectBlocks(pets);
    std::wstring listed;
    for (auto& b : blocks) listed += b.text + std::to_wstring(b.items.size()) + L" ";
    Expect("collected", listed, L"T4 base2 cat2 dog2 normal2 ");
    auto pick = [&](const std::string& marks, BlockMode mode) {
        std::vector<BlockMark> m;
        for (char c : marks) m.push_back(c == '+' ? BlockMark::Chosen : c == '-' ? BlockMark::Excluded : BlockMark::None);
        std::wstring s;
        for (bool b : PickItems(blocks, m, mode, pets.size())) s += b ? L'1' : L'0';
        return s;
    };
    Expect("pick one", pick("...+.", BlockMode::Any), L"1100");
    Expect("pick any", pick(".+.+.", BlockMode::Any), L"1110");
    Expect("pick all", pick(".+.+.", BlockMode::All), L"1000");
    Expect("pick any but", pick(".+.+-", BlockMode::Any), L"1010");
    Expect("pick all but", pick("..-..", BlockMode::Any), L"1100");
    Expect("pick nothing", pick(".....", BlockMode::All), L"0000");

    Release release;
    const std::string hash(64, 'a');
    if (!ParseRelease("1.2.3 " + hash + "\n", release) || release.version != "1.2.3" ||
        ParseRelease("1.2 " + hash, release) || ParseRelease("1.2.3/../x " + hash, release) ||
        ParseRelease("1.2.3 " + hash + "a", release) || ParseRelease("<html>", release) ||
        ParseRelease("", release)) { ++failures; puts("FAIL ParseRelease"); }
    if (!IsNewer("1.10.0", "1.9.9") || IsNewer("1.1.0", "1.1.0") || IsNewer("1.0.9", "1.1.0")) {
        ++failures; puts("FAIL IsNewer");
    }

    // Large selections must stay fast.
    std::vector<std::wstring> many;
    for (int i = 0; i < 3000; ++i)
        many.push_back(L"T_" + std::to_wstring(i * 7919) + L"_Some_Long_Shared_Name_" + std::to_wstring(i) + L"_x.tga");
    Expect("many", Show(Build(many, true).cells), L"T_%_Some_Long_Shared_Name_%_x.tga");

    puts(failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures;
}
