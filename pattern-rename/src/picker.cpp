#include "picker.h"

#include <algorithm>
#include <cmath>

#include "blocks.h"
#include "shell.h"
#include "ui.h"

namespace {

// Layout in device independent pixels.
constexpr float kPad = 16, kChipH = 30, kGap = 6, kChipPad = 11, kCountGap = 7;
constexpr float kFooter = 46, kWidth = 480, kMaxList = 420, kScrollbar = 10;
constexpr float kMaxChip = kWidth - 2 * kPad - kScrollbar;

class Picker : public Flyout {
public:
    bool Create(HINSTANCE instance) {
        return CreateFlyout(instance, L"PatternRenameBlocks", L"Select by block");
    }
    bool Open(HWND explorer);
    HWND Target() const { return anchor_; }
    using Flyout::Close;

private:
    FolderContents folder_;
    std::vector<Block> blocks_;
    std::vector<BlockMark> marks_;
    std::vector<D2D1_RECT_F> chips_;  // Positions inside the list before scrolling.
    std::vector<float> textWidths_;
    BlockMode mode_ = BlockMode::Any;
    bool pending_ = false;  // Blocks were marked with Shift, which is still held.
    float listH_ = 0, contentH_ = 0, scroll_ = 0;
    int hover_ = -1;
    size_t selected_ = 0;

    float Height() const override { return kPad + listH_ + kFooter; }
    D2D1_RECT_F ListRect() const { return {kPad, kPad, width_ - kPad, kPad + listH_}; }
    bool IsControl(D2D1_POINT_2F p) const override { return Inside(ListRect(), p); }
    void DrawAll() override;
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp) override;

    float Measure(const std::wstring& text, IDWriteTextFormat* format);
    void Arrange();
    int ChipAt(D2D1_POINT_2F p) const;
    void OnClick(int chip);
    void Apply();
    void Scroll(float delta);
    void SetHover(int chip);
};

Picker g_picker;

bool Picker::Open(HWND explorer) {
    anchor_ = explorer;
    if (!folder_.Load(explorer)) return false;
    blocks_ = CollectBlocks(folder_.Items());
    marks_.assign(blocks_.size(), BlockMark::None);
    mode_ = BlockMode::Any;
    pending_ = false;
    scroll_ = 0;
    hover_ = -1;
    selected_ = 0;
    ApplyTheme();
    width_ = kWidth;
    Arrange();
    Place(Placement::Corner);
    Present();
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

float Picker::Measure(const std::wstring& text, IDWriteTextFormat* format) {
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics = {};
    if (SUCCEEDED(dwrite_->CreateTextLayout(text.c_str(), (UINT32)text.size(), format, 10000, kChipH, &layout)))
        layout->GetMetrics(&metrics);
    return std::ceil(metrics.width) + 1;
}

// Flows the chips into rows.
void Picker::Arrange() {
    chips_.clear();
    textWidths_.clear();
    float x = 0, y = 0;
    for (const Block& block : blocks_) {
        const float count = Measure(std::to_wstring(block.items.size()), captionFormat_.Get());
        const float text = std::min(Measure(block.text, bodyFormat_.Get()),
                                    kMaxChip - count - kCountGap - 2 * kChipPad);
        const float w = text + count + kCountGap + 2 * kChipPad;
        if (x > 0 && x + w > kMaxChip) {
            x = 0;
            y += kChipH + kGap;
        }
        chips_.push_back({x, y, x + w, y + kChipH});
        textWidths_.push_back(text);
        x += w + kGap;
    }
    contentH_ = y + kChipH;
    listH_ = std::min(contentH_, kMaxList);
}

int Picker::ChipAt(D2D1_POINT_2F p) const {
    if (!Inside(ListRect(), p)) return -1;
    p.x -= kPad;
    p.y += scroll_ - kPad;
    for (size_t i = 0; i < chips_.size(); ++i)
        if (Inside(chips_[i], p)) return (int)i;
    return -1;
}

void Picker::OnClick(int chip) {
    if (chip < 0) return;
    BlockMark& mark = marks_[chip];
    if (KeyDown(VK_MENU)) {
        // Takes a chosen block out, or hides the items of any other block.
        mark = mark == BlockMark::None ? BlockMark::Excluded : BlockMark::None;
        Apply();
    } else if (KeyDown(VK_CONTROL) || KeyDown(VK_SHIFT)) {
        mark = mark == BlockMark::Chosen ? BlockMark::None : BlockMark::Chosen;
        mode_ = KeyDown(VK_CONTROL) ? BlockMode::All : BlockMode::Any;
        // With Shift the selection changes when the key is released.
        if (mode_ == BlockMode::Any) pending_ = true;
        else Apply();
    } else {
        std::fill(marks_.begin(), marks_.end(), BlockMark::None);
        marks_[chip] = BlockMark::Chosen;
        mode_ = BlockMode::Any;
        Apply();
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void Picker::Apply() {
    pending_ = false;
    const std::vector<bool> picked = PickItems(blocks_, marks_, mode_, folder_.Items().size());
    selected_ = std::count(picked.begin(), picked.end(), true);
    // The folder was closed or left, so there is nothing more to control.
    if (!folder_.Select(picked)) PostMessageW(hwnd, WM_CLOSE, 0, 0);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void Picker::Scroll(float delta) {
    scroll_ = std::max(0.f, std::min(scroll_ + delta, contentH_ - listH_));
    SetHover(ChipAt(CursorDips()));
    InvalidateRect(hwnd, nullptr, FALSE);
}

void Picker::SetHover(int chip) {
    if (chip == hover_) return;
    hover_ = chip;
    InvalidateRect(hwnd, nullptr, FALSE);
}

void Picker::DrawAll() {
    target_->Clear(theme_.back);
    const D2D1_RECT_F list = ListRect();
    target_->PushAxisAlignedClip({list.left - 1, list.top - 1, list.right + 1, list.bottom + 1},
                                 D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = 0; i < chips_.size(); ++i) {
        D2D1_RECT_F r = chips_[i];
        r = {r.left + kPad, r.top + kPad - scroll_, r.right + kPad, r.bottom + kPad - scroll_};
        if (r.bottom < list.top || r.top > list.bottom) continue;
        const bool chosen = marks_[i] == BlockMark::Chosen, excluded = marks_[i] == BlockMark::Excluded;
        const D2D1_COLOR_F text = chosen ? theme_.onAccent : excluded ? theme_.error : theme_.text;
        Fill(r, 4, chosen ? theme_.accent : theme_.button);
        if (!chosen && (int)i == hover_) Fill(r, 4, theme_.chip);
        if (!chosen) Outline(r, 4, excluded ? theme_.error : theme_.border);
        const float split = r.left + kChipPad + textWidths_[i];
        Text(blocks_[i].text, bodyFormat_.Get(), {r.left + kChipPad, r.top, split + 1, r.bottom}, text);
        if (excluded) {
            const float y = std::round((r.top + r.bottom) / 2) + 1;
            Fill({r.left + kChipPad, y, split, y + 1}, 0, theme_.error);
        }
        Text(std::to_wstring(blocks_[i].items.size()), captionFormat_.Get(),
             {split + kCountGap, r.top, r.right, r.bottom}, chosen || excluded ? text : theme_.dim);
    }
    target_->PopAxisAlignedClip();
    if (contentH_ > listH_) {
        const float size = std::max(24.f, listH_ * listH_ / contentH_);
        const float top = kPad + (listH_ - size) * scroll_ / (contentH_ - listH_);
        Fill({width_ - kPad + 4, top, width_ - kPad + 7, top + size}, 1.5f, theme_.fieldEdge);
    }

    const float top = kPad + listH_ + 10, bottom = Height() - 10;
    const std::wstring total = std::to_wstring(folder_.Items().size());
    Text(std::to_wstring(selected_) + L" of " + total + L" selected", captionFormat_.Get(),
         {kPad, top, width_ / 2, bottom}, theme_.dim);
    Text(L"Shift: any    Ctrl: all    Alt: exclude", captionFormat_.Get(),
         {width_ / 2 - 20, top, width_ - kPad, bottom}, theme_.dim, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

LRESULT Picker::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        // Windows reports clicks made with Alt as ordinary ones, without WM_SYS messages.
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            OnClick(ChipAt(ToDips(lp)));
            return 0;
        case WM_MOUSEMOVE: {
            SetHover(ChipAt(ToDips(lp)));
            TRACKMOUSEEVENT track = {sizeof track, TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            SetHover(-1);
            return 0;
        case WM_MOUSEWHEEL:
            Scroll(-GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA * 2 * (kChipH + kGap));
            return 0;
        case WM_KEYUP:
            if (wp == VK_SHIFT && pending_) Apply();
            return 0;
        case WM_KILLFOCUS:
            if (pending_) Apply();
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE || wp == VK_RETURN) Close();
            else if (wp == VK_DOWN) Scroll(kChipH + kGap);
            else if (wp == VK_UP) Scroll(-kChipH - kGap);
            else if (wp == VK_NEXT) Scroll(listH_);
            else if (wp == VK_PRIOR) Scroll(-listH_);
            return 0;
    }
    return Flyout::Handle(msg, wp, lp);
}

}  // namespace

bool ShowBlockWindow(HINSTANCE instance, HWND explorer) {
    if (!g_picker.Create(instance)) return false;
    if (g_picker.Open(explorer)) return true;
    g_picker.Close();
    return false;
}

void CloseBlockWindow() {
    if (g_picker.hwnd) g_picker.Close();
}

HWND BlockWindowTarget(HWND hwnd) { return hwnd && hwnd == g_picker.hwnd ? g_picker.Target() : nullptr; }
