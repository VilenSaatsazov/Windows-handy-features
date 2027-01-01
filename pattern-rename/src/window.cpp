#include "window.h"

#include <imm.h>

#include <algorithm>
#include <cmath>

#include "shell.h"
#include "ui.h"
#include "update.h"

namespace {

// Layout in device independent pixels.
constexpr float kPad = 16, kFieldH = 36, kFieldPad = 11, kRowGap = 12, kBox = 20;
constexpr float kHeight = kPad + kFieldH + kRowGap + kBox + kPad;
constexpr float kPromptHeight = 104, kButtonW = 128, kButtonH = 32, kButtonGap = 8;
constexpr float kUpdateHeight = 52;
constexpr float kMinWidth = 520, kMaxWidth = 960;
constexpr float kChipW = 28, kChipH = 22;
constexpr UINT_PTR kCaretTimer = 1;
constexpr wchar_t kSettingsKey[] = L"Software\\PatternRename";
constexpr wchar_t kByCharacters[] = L"MatchByCharacters";
constexpr wchar_t kCheckText[] = L"Match by characters";

// Reserves room for a wildcard chip inside the text layout; the window paints the chip itself.
class ChipObject : public IDWriteInlineObject {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteInlineObject)) {
            *out = this;
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    // The only instance is static, so reference counting is not needed.
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE Draw(void*, IDWriteTextRenderer*, FLOAT, FLOAT, BOOL, BOOL,
                                   IUnknown*) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMetrics(DWRITE_INLINE_OBJECT_METRICS* m) override {
        *m = {kChipW, 16, 13, FALSE};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetOverhangMetrics(DWRITE_OVERHANG_METRICS* m) override {
        *m = {};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBreakConditions(DWRITE_BREAK_CONDITION* before,
                                                 DWRITE_BREAK_CONDITION* after) override {
        *before = *after = DWRITE_BREAK_CONDITION_NEUTRAL;
        return S_OK;
    }
};
ChipObject g_chipObject;

using SharedValues = std::shared_ptr<const WildValues>;

struct EditState {
    Cells cells;
    SharedValues values;
    bool byCharacters = false;
    size_t caret = 0, anchor = 0;
};

enum class Focus { Field, Check, Update, Yes, No };
enum class EditKind { None, Typing, Deleting, Other };

class Window : public Flyout {
public:
    bool Create(HINSTANCE instance) {
        return CreateFlyout(instance, L"PatternRenameFlyout", L"Pattern Rename");
    }
    void Open(HWND anchor, std::vector<Entry> items);
    void SyncUpdate();

private:
    // Content.
    std::vector<Entry> items_;
    EditState s_;
    std::vector<EditState> undo_, redo_;
    EditKind lastEdit_ = EditKind::None;
    std::wstring message_;
    std::vector<size_t> conflicts_;
    std::vector<std::wstring> numbered_;

    // Interface state.
    float scroll_ = 0;
    Focus focus_ = Focus::Field;
    UpdateState update_ = UpdateState::None;
    bool dragging_ = false, caretOn_ = true, showFocus_ = false;

    // Clipboard content that still contains live wildcards.
    Cells clip_;
    SharedValues clipValues_;
    DWORD clipSequence_ = 0;

    ComPtr<IDWriteTextLayout> layout_;
    std::vector<float> offsets_;  // Caret position before every cell and after the last one.
    std::vector<bool> stops_;     // Whether the caret may stop there.

    bool Prompting() const { return !conflicts_.empty(); }
    bool ShowsUpdate() const { return !Prompting() && update_ != UpdateState::None; }
    bool CanUpdate() const { return ShowsUpdate() && update_ != UpdateState::Downloading; }
    float Height() const override {
        return kHeight + (Prompting() ? kPromptHeight : ShowsUpdate() ? kUpdateHeight : 0);
    }
    D2D1_RECT_F FieldRect() const { return {kPad, kPad, width_ - kPad, kPad + kFieldH}; }
    D2D1_RECT_F CheckRect() const {
        float y = kPad + kFieldH + kRowGap;
        return {kPad, y, kPad + 160, y + kBox};
    }
    D2D1_RECT_F ButtonRect(bool yes) const {
        float right = width_ - kPad - (yes ? kButtonW + kButtonGap : 0), bottom = Height() - kPad;
        return {right - kButtonW, bottom - kButtonH, right, bottom};
    }
    D2D1_RECT_F UpdateRect() const { return ButtonRect(false); }
    bool IsControl(D2D1_POINT_2F p) const override {
        if (Prompting()) return Inside(ButtonRect(true), p) || Inside(ButtonRect(false), p);
        return dragging_ || Inside(FieldRect(), p) || Inside(CheckRect(), p) ||
               (CanUpdate() && Inside(UpdateRect(), p));
    }

    void Relayout();
    void Refresh();
    float CaretX(size_t pos) const;
    size_t HitTest(float x) const;
    size_t Step(size_t pos, bool forward, bool word) const;
    void MoveCaret(size_t pos, bool extend);
    void SelectWord(size_t pos);

    void Checkpoint(EditKind kind);
    void Restore(std::vector<EditState>& from, std::vector<EditState>& to);
    void Replace(const Cells& cells, EditKind kind);
    void InsertText(const std::wstring& text, EditKind kind);
    void Copy();
    void Paste();
    void ToggleMode();
    std::vector<std::wstring> NewNames() const;
    void Commit();
    void Finish(const std::vector<std::wstring>& names);
    void SetPrompt(std::vector<size_t> conflicts);

    void OnKey(WPARAM key, bool repeat);
    void OnMouseDown(D2D1_POINT_2F p);
    void Activate(Focus what);

    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp) override;
    void DrawAll() override;
    void Button(const D2D1_RECT_F& r, Focus id, bool accent, const wchar_t* text);
};

Window g_window;

void Window::Open(HWND anchor, std::vector<Entry> items) {
    anchor_ = anchor;
    items_ = std::move(items);
    undo_.clear();
    redo_.clear();
    lastEdit_ = EditKind::None;
    message_.clear();
    conflicts_.clear();
    focus_ = Focus::Field;
    dragging_ = showFocus_ = false;
    scroll_ = 0;

    std::vector<std::wstring> names;
    std::vector<bool> folders;
    for (const auto& item : items_) {
        names.push_back(item.name);
        folders.push_back(item.folder);
    }
    s_ = {};
    s_.byCharacters = ReadDword(kSettingsKey, kByCharacters, 0) != 0;
    Pattern pattern = BuildPattern(names, folders, s_.byCharacters);
    s_.cells = std::move(pattern.cells);
    s_.values = std::make_shared<const WildValues>(std::move(pattern.values));
    // Start editing right before the extension when all items share one.
    size_t dot = s_.cells.size();
    if (std::none_of(folders.begin(), folders.end(), [](bool f) { return f; }))
        for (size_t i = s_.cells.size(); i-- > 1;)
            if (s_.cells[i].wild < 0 && s_.cells[i].ch == L'.') {
                dot = i;
                break;
            }
    s_.caret = s_.anchor = dot;

    update_ = GetUpdateState();
    ApplyTheme();
    Relayout();
    DWRITE_TEXT_METRICS metrics = {};
    if (layout_) layout_->GetMetrics(&metrics);
    width_ = std::clamp(metrics.widthIncludingTrailingWhitespace + 2 * (kPad + kFieldPad) + 80,
                        kMinWidth, kMaxWidth);
    Place(Placement::Center);
    Present();
    Refresh();
}

void Window::SyncUpdate() {
    update_ = GetUpdateState();
    if (focus_ == Focus::Update && !CanUpdate()) focus_ = Focus::Field;
    Place(Placement::Keep);
    Refresh();
}

// ---- Text layout and caret ----

void Window::Relayout() {
    std::wstring text;
    for (const Cell& c : s_.cells) text += c.wild < 0 ? c.ch : L'\xFFFC';
    offsets_.assign(text.size() + 1, 0);
    stops_.assign(text.size() + 1, true);
    layout_.Reset();
    if (FAILED(dwrite_->CreateTextLayout(text.c_str(), (UINT32)text.size(), bodyFormat_.Get(), 0,
                                         kFieldH, &layout_)))
        return;
    DWRITE_TRIMMING none = {DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0};
    layout_->SetTrimming(&none, nullptr);
    for (UINT32 i = 0; i < s_.cells.size(); ++i)
        if (s_.cells[i].wild >= 0) layout_->SetInlineObject(&g_chipObject, {i, 1});

    UINT32 count = 0;
    layout_->GetClusterMetrics(nullptr, 0, &count);
    std::vector<DWRITE_CLUSTER_METRICS> clusters(count);
    if (!count || FAILED(layout_->GetClusterMetrics(clusters.data(), count, &count))) return;
    size_t at = 0;
    for (const auto& cluster : clusters) {
        // The caret must not stop inside a cluster, such as a surrogate pair.
        for (size_t i = 1; i <= cluster.length && at + i < offsets_.size(); ++i) {
            offsets_[at + i] = offsets_[at] + (i == cluster.length ? cluster.width : 0);
            stops_[at + i] = i == cluster.length;
        }
        at += cluster.length;
    }
}

void Window::Refresh() {
    const float room = width_ - 2 * (kPad + kFieldPad), x = CaretX(s_.caret);
    const float end = CaretX(s_.cells.size());
    scroll_ = std::max(0.f, std::min(scroll_, end + 2 - room));
    if (x < scroll_) scroll_ = x;
    if (x > scroll_ + room - 2) scroll_ = x - room + 2;
    caretOn_ = true;
    const UINT blink = GetCaretBlinkTime();
    if (blink != INFINITE && blink) SetTimer(hwnd, kCaretTimer, blink, nullptr);
    // The invisible system caret guides screen magnifiers and input method windows.
    const float scale = dpi_ / 96;
    const POINT at = {(LONG)((kPad + kFieldPad + x - scroll_) * scale), (LONG)((kPad + 8) * scale)};
    SetCaretPos(at.x, at.y);
    if (HIMC imc = ImmGetContext(hwnd)) {
        COMPOSITIONFORM form = {CFS_POINT, at, {}};
        ImmSetCompositionWindow(imc, &form);
        ImmReleaseContext(hwnd, imc);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

float Window::CaretX(size_t pos) const { return pos < offsets_.size() ? offsets_[pos] : 0; }

size_t Window::HitTest(float x) const {
    x += scroll_ - kPad - kFieldPad;
    size_t pos = 0;
    // Move on while the point is past the middle of the next cluster.
    while (pos < s_.cells.size()) {
        const size_t next = Step(pos, true, false);
        if (next <= pos || x < (offsets_[pos] + offsets_[next]) / 2) break;
        pos = next;
    }
    return pos;
}

size_t Window::Step(size_t pos, bool forward, bool word) const {
    const Cells& c = s_.cells;
    if (word) {
        // A run of word characters, a run of other characters or a single chip.
        auto kind = [&](size_t i) { return c[i].wild >= 0 ? 2 : IsWordChar(c[i].ch) ? 1 : 0; };
        if (forward) {
            if (pos >= c.size()) return pos;
            const int k = kind(pos++);
            while (k != 2 && pos < c.size() && kind(pos) == k) ++pos;
        } else {
            if (!pos) return pos;
            const int k = kind(--pos);
            while (k != 2 && pos && kind(pos - 1) == k) --pos;
        }
        return pos;
    }
    if (forward) {
        while (pos < c.size() && !stops_[++pos]) {}
    } else {
        while (pos && !stops_[--pos]) {}
    }
    return pos;
}

void Window::MoveCaret(size_t pos, bool extend) {
    s_.caret = pos;
    if (!extend) s_.anchor = pos;
    lastEdit_ = EditKind::None;
    Refresh();
}

void Window::SelectWord(size_t pos) {
    if (s_.cells.empty()) return;
    pos = std::min(pos, s_.cells.size() - 1);
    size_t end = Step(pos, true, true);
    s_.anchor = Step(end, false, true);
    MoveCaret(end, true);
}

// ---- Editing ----

void Window::Checkpoint(EditKind kind) {
    if (kind == EditKind::Other || kind != lastEdit_) undo_.push_back(s_);
    redo_.clear();
    lastEdit_ = kind;
}

void Window::Restore(std::vector<EditState>& from, std::vector<EditState>& to) {
    if (from.empty()) return;
    to.push_back(s_);
    s_ = from.back();
    from.pop_back();
    lastEdit_ = EditKind::None;
    message_.clear();
    Relayout();
    Refresh();
}

void Window::Replace(const Cells& cells, EditKind kind) {
    const size_t from = std::min(s_.caret, s_.anchor), to = std::max(s_.caret, s_.anchor);
    if (from == to && cells.empty()) return;
    Checkpoint(kind);
    s_.cells.erase(s_.cells.begin() + from, s_.cells.begin() + to);
    s_.cells.insert(s_.cells.begin() + from, cells.begin(), cells.end());
    s_.caret = s_.anchor = from + cells.size();
    message_.clear();
    Relayout();
    Refresh();
}

void Window::InsertText(const std::wstring& text, EditKind kind) {
    Cells cells;
    bool rejected = false;
    for (wchar_t c : text) {
        if (IsForbiddenChar(c)) rejected = true;
        else cells.push_back({c, -1});
    }
    if (!cells.empty()) Replace(cells, kind);
    if (rejected) {
        message_ = L"A name can't contain \\ / : * ? \" < > |";
        MessageBeep(MB_OK);
        Refresh();
    }
}

void Window::Copy() {
    const size_t from = std::min(s_.caret, s_.anchor), to = std::max(s_.caret, s_.anchor);
    if (from == to || !OpenClipboard(hwnd)) return;
    clip_.assign(s_.cells.begin() + from, s_.cells.begin() + to);
    clipValues_ = s_.values;
    EmptyClipboard();
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (clip_.size() + 1) * sizeof(wchar_t))) {
        wchar_t* p = (wchar_t*)GlobalLock(memory);
        for (const Cell& c : clip_) *p++ = c.wild < 0 ? c.ch : L'%';
        *p = 0;
        GlobalUnlock(memory);
        if (!SetClipboardData(CF_UNICODETEXT, memory)) GlobalFree(memory);
    }
    CloseClipboard();
    clipSequence_ = GetClipboardSequenceNumber();
}

void Window::Paste() {
    // Our own clipboard content keeps its wildcards as long as they mean the same thing.
    if (clipValues_ == s_.values && clipSequence_ == GetClipboardSequenceNumber()) {
        Replace(clip_, EditKind::Other);
        return;
    }
    if (!OpenClipboard(hwnd)) return;
    std::wstring text;
    if (HANDLE memory = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* p = (const wchar_t*)GlobalLock(memory)) text = p;
        GlobalUnlock(memory);
    }
    CloseClipboard();
    while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r')) text.pop_back();
    InsertText(text, EditKind::Other);
}

std::vector<std::wstring> Window::NewNames() const {
    std::vector<std::wstring> names;
    for (const auto& values : *s_.values) names.push_back(ApplyPattern(s_.cells, values));
    return names;
}

void Window::ToggleMode() {
    // Matching the edited names, not the original ones, keeps the changes made so far.
    std::vector<bool> folders;
    for (const auto& item : items_) folders.push_back(item.folder);
    Checkpoint(EditKind::Other);
    s_.byCharacters = !s_.byCharacters;
    Pattern pattern = BuildPattern(NewNames(), folders, s_.byCharacters);
    s_.cells = std::move(pattern.cells);
    s_.values = std::make_shared<const WildValues>(std::move(pattern.values));
    s_.caret = s_.anchor = s_.cells.size();
    message_.clear();
    const DWORD value = s_.byCharacters;
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, kByCharacters, REG_DWORD, &value, sizeof value);
    Relayout();
    Refresh();
}

void Window::Commit() {
    std::vector<std::wstring> names = NewNames();
    for (size_t i = 0; i < names.size(); ++i) {
        if (names[i] == items_[i].name) continue;
        const wchar_t* text = nullptr;
        switch (CheckName(names[i])) {
            case NameError::None: continue;
            case NameError::Empty: text = L"A name can't be empty"; break;
            case NameError::BadChar: text = L"A name can't contain \\ / : * ? \" < > |"; break;
            case NameError::BadEnd: text = L"A name can't end with a space or a period"; break;
            case NameError::Reserved: text = L"This name is reserved by Windows"; break;
            case NameError::TooLong: text = L"A name can't be longer than 255 characters"; break;
        }
        message_ = text;
        MessageBeep(MB_OK);
        Refresh();
        return;
    }
    std::vector<size_t> conflicts = FindConflicts(items_, names, FileExists);
    if (conflicts.empty()) {
        Finish(names);
        return;
    }
    NumberConflicts(items_, conflicts, names, FileExists);
    numbered_ = std::move(names);
    SetPrompt(std::move(conflicts));
}

void Window::Finish(const std::vector<std::wstring>& names) {
    for (const auto& name : names)
        if (CheckName(name) == NameError::TooLong) {
            SetPrompt({});
            message_ = L"A name can't be longer than 255 characters";
            Refresh();
            return;
        }
    const std::vector<Entry> items = items_;
    const std::vector<std::wstring> newNames = names;
    Close();
    RenameEntries(items, newNames);
}

void Window::SetPrompt(std::vector<size_t> conflicts) {
    conflicts_ = std::move(conflicts);
    focus_ = Prompting() ? Focus::Yes : Focus::Field;
    showFocus_ = false;
    message_.clear();
    Place(Placement::Keep);
    Refresh();
}

// ---- Input ----

void Window::Activate(Focus what) {
    if (what == Focus::Check) ToggleMode();
    else if (what == Focus::Update) InstallUpdate();
    else if (what == Focus::No) SetPrompt({});
    else if (what == Focus::Yes) Finish(numbered_);
}

void Window::OnKey(WPARAM key, bool repeat) {
    const bool ctrl = KeyDown(VK_CONTROL) && !KeyDown(VK_MENU), shift = KeyDown(VK_SHIFT);
    if (key == VK_ESCAPE) {
        if (Prompting()) SetPrompt({});
        else Close();
        return;
    }
    if (key == VK_RETURN) {
        // Holding Enter must not confirm the numbering prompt by accident.
        if (repeat) return;
        if (Prompting() || focus_ == Focus::Update) Activate(focus_);
        else Commit();
        return;
    }
    if (key == VK_TAB) {
        if (Prompting()) focus_ = focus_ == Focus::Yes ? Focus::No : Focus::Yes;
        else if (focus_ == Focus::Field) focus_ = shift && CanUpdate() ? Focus::Update : Focus::Check;
        else if (focus_ == Focus::Check) focus_ = !shift && CanUpdate() ? Focus::Update : Focus::Field;
        else focus_ = shift ? Focus::Check : Focus::Field;
        showFocus_ = true;
        Refresh();
        return;
    }
    if (Prompting()) {
        if (key == VK_LEFT || key == VK_RIGHT) {
            focus_ = key == VK_LEFT ? Focus::Yes : Focus::No;
            showFocus_ = true;
            Refresh();
        } else if (key == VK_SPACE && !repeat) {
            Activate(focus_);
        }
        return;
    }
    if (focus_ != Focus::Field) {
        if (key == VK_SPACE && !repeat) Activate(focus_);
        return;
    }
    const bool selected = s_.caret != s_.anchor;
    switch (key) {
        case VK_LEFT:
        case VK_RIGHT: {
            const bool forward = key == VK_RIGHT;
            if (selected && !shift && !ctrl)
                MoveCaret(forward ? std::max(s_.caret, s_.anchor) : std::min(s_.caret, s_.anchor), false);
            else MoveCaret(Step(s_.caret, forward, ctrl), shift);
            break;
        }
        case VK_HOME: MoveCaret(0, shift); break;
        case VK_END: MoveCaret(s_.cells.size(), shift); break;
        case VK_BACK:
        case VK_DELETE:
            if (key == VK_DELETE && shift) {
                Copy();
                Replace({}, EditKind::Other);
                break;
            }
            if (!selected) s_.anchor = Step(s_.caret, key == VK_DELETE, ctrl);
            Replace({}, selected || ctrl ? EditKind::Other : EditKind::Deleting);
            break;
        case VK_INSERT:
            if (shift) Paste();
            else if (ctrl) Copy();
            break;
        default:
            if (!ctrl) break;
            if (key == 'A') {
                s_.anchor = 0;
                MoveCaret(s_.cells.size(), true);
            } else if (key == 'C') {
                Copy();
            } else if (key == 'X') {
                Copy();
                Replace({}, EditKind::Other);
            } else if (key == 'V') {
                Paste();
            } else if (key == 'Y' || (key == 'Z' && shift)) {
                Restore(redo_, undo_);
            } else if (key == 'Z') {
                Restore(undo_, redo_);
            }
    }
}

void Window::OnMouseDown(D2D1_POINT_2F p) {
    showFocus_ = false;
    if (Prompting()) {
        if (Inside(ButtonRect(true), p)) Activate(Focus::Yes);
        else if (Inside(ButtonRect(false), p)) Activate(Focus::No);
        return;
    }
    if (Inside(CheckRect(), p)) {
        focus_ = Focus::Field;
        Activate(Focus::Check);
    } else if (CanUpdate() && Inside(UpdateRect(), p)) {
        Activate(Focus::Update);
    } else if (Inside(FieldRect(), p)) {
        focus_ = Focus::Field;
        dragging_ = true;
        SetCapture(hwnd);
        MoveCaret(HitTest(p.x), KeyDown(VK_SHIFT));
    }
}

// ---- Painting ----

void Window::Button(const D2D1_RECT_F& r, Focus id, bool accent, const wchar_t* text) {
    Fill(r, 4, accent ? theme_.accent : theme_.button);
    if (!accent) Outline(r, 4, theme_.border);
    Text(text, bodyFormat_.Get(), r, accent ? theme_.onAccent : theme_.text,
         DWRITE_TEXT_ALIGNMENT_CENTER);
    if (showFocus_ && focus_ == id)
        Outline({r.left - 3, r.top - 3, r.right + 3, r.bottom + 3}, 6, theme_.text, 2);
}

void Window::DrawAll() {
    target_->Clear(theme_.back);

    // Pattern field.
    const D2D1_RECT_F field = FieldRect();
    const bool active = focus_ == Focus::Field && GetFocus() == hwnd && !Prompting();
    Fill(field, 4, theme_.field);
    Outline(field, 4, theme_.border);
    const float line = active ? 2.f : 1.f;
    target_->PushAxisAlignedClip({field.left, field.bottom - line, field.right, field.bottom},
                                 D2D1_ANTIALIAS_MODE_ALIASED);
    Fill(field, 4, active ? theme_.accent : theme_.fieldEdge);
    target_->PopAxisAlignedClip();

    const float left = field.left + kFieldPad - scroll_;
    const size_t from = std::min(s_.caret, s_.anchor), to = std::max(s_.caret, s_.anchor);
    target_->PushAxisAlignedClip({field.left + 4, field.top + 1, field.right - 4, field.bottom - 2},
                                 D2D1_ANTIALIAS_MODE_ALIASED);
    if (layout_ && !s_.cells.empty()) {
        brush_->SetColor(theme_.text);
        target_->DrawTextLayout({left, field.top}, layout_.Get(), brush_.Get());
        if (from != to) {
            // Repaint the selection over an accent background with the matching text color.
            const D2D1_RECT_F mark = {left + CaretX(from), field.top + 7, left + CaretX(to),
                                      field.bottom - 7};
            Fill(mark, 0, theme_.accent);
            target_->PushAxisAlignedClip(mark, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            brush_->SetColor(theme_.onAccent);
            target_->DrawTextLayout({left, field.top}, layout_.Get(), brush_.Get());
            target_->PopAxisAlignedClip();
        }
    }
    const float middle = (field.top + field.bottom) / 2;
    for (size_t i = 0; i < s_.cells.size(); ++i) {
        if (s_.cells[i].wild < 0) continue;
        const bool selected = i >= from && i < to;
        const float x = left + CaretX(i);
        const D2D1_RECT_F chip = {x + 2, middle - kChipH / 2, x + kChipW - 2, middle + kChipH / 2};
        if (!selected) Fill(chip, 4, theme_.chip);
        Outline(chip, 4, selected ? theme_.onAccent : theme_.accent);
        Text(L"%", captionFormat_.Get(), chip, selected ? theme_.onAccent : theme_.accent,
             DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (active && caretOn_) {
        const float x = std::round((left + CaretX(s_.caret)) * dpi_ / 96) * 96 / dpi_;
        Fill({x, middle - 9, x + 1, middle + 9}, 0, theme_.text);
    }
    target_->PopAxisAlignedClip();

    // Matching option.
    const D2D1_RECT_F check = CheckRect();
    const D2D1_RECT_F box = {check.left, check.top, check.left + kBox, check.top + kBox};
    Fill(box, 4, s_.byCharacters ? theme_.accent : theme_.field);
    if (s_.byCharacters) {
        brush_->SetColor(theme_.onAccent);
        target_->DrawLine({box.left + 5.5f, box.top + 10.5f}, {box.left + 8.5f, box.top + 13.5f},
                          brush_.Get(), 1.4f);
        target_->DrawLine({box.left + 8.5f, box.top + 13.5f}, {box.left + 14.5f, box.top + 7},
                          brush_.Get(), 1.4f);
    } else {
        Outline(box, 4, theme_.fieldEdge);
    }
    Text(kCheckText, bodyFormat_.Get(), {box.right + 8, box.top, check.right + 16, box.bottom},
         theme_.text, DWRITE_TEXT_ALIGNMENT_LEADING);
    if (showFocus_ && focus_ == Focus::Check)
        Outline({check.left - 4, check.top - 4, check.right + 8, check.bottom + 4}, 6, theme_.text, 2);

    // Item count or a problem with the names.
    const std::wstring status =
        !message_.empty() ? message_
                          : std::to_wstring(items_.size()) + (items_.size() == 1 ? L" item" : L" items");
    Text(status, captionFormat_.Get(), {check.right + 24, check.top, width_ - kPad, check.bottom},
         message_.empty() ? theme_.dim : theme_.error, DWRITE_TEXT_ALIGNMENT_TRAILING);

    if (Prompting()) {
        const float top = kHeight;
        Fill({0, top - 4, width_, top - 3}, 0, theme_.border);
        const std::wstring count = std::to_wstring(conflicts_.size());
        Text(conflicts_.size() == 1 ? L"1 item would get a name that is already in use."
                                    : count + L" items would get a name that is already in use.",
             bodyFormat_.Get(), {kPad, top + 4, width_ - kPad, top + 24}, theme_.text,
             DWRITE_TEXT_ALIGNMENT_LEADING);
        Text(L"Add numbers? Example: " + numbered_[conflicts_[0]], captionFormat_.Get(),
             {kPad, top + 26, width_ - kPad, top + 44}, theme_.dim, DWRITE_TEXT_ALIGNMENT_LEADING);
        Button(ButtonRect(true), Focus::Yes, true, L"Add numbers");
        Button(ButtonRect(false), Focus::No, false, L"Back");
    }

    if (ShowsUpdate()) {
        const D2D1_RECT_F button = UpdateRect();
        Fill({0, kHeight - 4, width_, kHeight - 3}, 0, theme_.border);
        const std::wstring text =
            update_ == UpdateState::Available     ? L"Update available: " + AvailableVersion()
            : update_ == UpdateState::Downloading ? L"Updating to " + AvailableVersion() + L"..."
                                                  : L"The update failed. Try again later.";
        Text(text, bodyFormat_.Get(), {kPad, button.top, button.left - 8, button.bottom},
             update_ == UpdateState::Failed ? theme_.error : theme_.text,
             DWRITE_TEXT_ALIGNMENT_LEADING);
        if (CanUpdate())
            Button(button, Focus::Update, false, update_ == UpdateState::Failed ? L"Retry" : L"Update");
    }
}

LRESULT Window::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    const HWND self = hwnd;
    switch (msg) {
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && !Prompting() && Inside(FieldRect(), CursorDips())) {
                SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                return TRUE;
            }
            break;
        case WM_DPICHANGED:
            Flyout::Handle(msg, wp, lp);
            Refresh();
            return 0;
        case WM_SETFOCUS:
            CreateCaret(self, nullptr, 1, (int)(18 * dpi_ / 96));
            Refresh();
            return 0;
        case WM_KILLFOCUS:
            KillTimer(self, kCaretTimer);
            DestroyCaret();
            InvalidateRect(self, nullptr, FALSE);
            return 0;
        case WM_TIMER:
            caretOn_ = !caretOn_;
            InvalidateRect(self, nullptr, FALSE);
            return 0;
        case WM_KEYDOWN:
            OnKey(wp, (lp & (1 << 30)) != 0);
            return 0;
        case WM_CHAR:
            if (wp >= 32 && wp != 127 && focus_ == Focus::Field && !Prompting())
                InsertText(std::wstring(1, (wchar_t)wp), EditKind::Typing);
            return 0;
        case WM_LBUTTONDOWN:
            OnMouseDown(ToDips(lp));
            return 0;
        case WM_LBUTTONDBLCLK: {
            const D2D1_POINT_2F p = ToDips(lp);
            if (!Prompting() && Inside(FieldRect(), p)) SelectWord(HitTest(p.x));
            else OnMouseDown(p);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (dragging_) MoveCaret(HitTest(ToDips(lp).x), true);
            return 0;
        case WM_LBUTTONUP:
            if (dragging_) ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            dragging_ = false;
            return 0;
    }
    return Flyout::Handle(msg, wp, lp);
}

}  // namespace

bool ShowRenameWindow(HINSTANCE instance, HWND anchor, std::vector<Entry> items) {
    if (items.empty() || !g_window.Create(instance)) return false;
    g_window.Open(anchor, std::move(items));
    return true;
}

HWND RenameWindow() { return g_window.hwnd; }

void RefreshRenameWindow() {
    if (g_window.hwnd) g_window.SyncUpdate();
}
