#include "game/panel/layout.hpp"

#include <algorithm>
#include <utility>

#include "game/panel/text.hpp"

namespace coop::panel {

namespace {

constexpr float kLeftEdge = kInset + float(kLeft), kRightEdge = kPanelWidth - kInset - float(kRight);
const char* const kWeak = "<alpha=#99>";  // of the colour, 60 %

/// Puts parts below each other.
class Column {
public:
    explicit Column(Layout& layout) : layout_(layout) {}
    ~Column() { layout_.height = y_ + float(kBottom) + kInset; }

    /// The upper edge of the next part.
    float next(float height) {
        if (parts_++ > 0) y_ += kSpacing;
        return std::exchange(y_, y_ + height);
    }
    void gap() { next(kGap); }

    void put(Piece::Kind kind, Box box, std::string text = {}, float font = 0, Command command = {}) {
        layout_.pieces.push_back({kind, box, std::move(text), font, std::move(command)});
    }

    /// `lines`: room for so many at least; what it does not need stays free below it.
    void text(const std::string& text, float font, bool weak, int lines = 0) {
        if (text.empty()) return;
        const float line = font * kLineHeight, height = float(lines_of(text)) * line;
        put(Piece::Kind::Text, {kLeftEdge, next(std::max(height, float(lines) * line)), kRoom, height}, (weak ? kWeak : "") + text, font);
    }

    /// Side by side, in the middle of the room.
    void buttons(const Button* first, int count, float width, float height, float font) {
        const float all = float(count) * width + float(count - 1) * kSpacing, y = next(height);
        for (int i = 0; i < count; i++)
            if (!first[i].label.empty())
                put(Piece::Kind::Button, {kLeftEdge + (kRoom - all) / 2 + float(i) * (width + kSpacing), y, width, height}, first[i].label, font, first[i].command);
    }

    void rows(const std::vector<Row>& rows, float row_height) {
        const float height = float(rows.size()) * row_height + float(rows.size() - 1) * kRowLine;
        float y = next(height);
        put(Piece::Kind::Shade, {kLeftEdge, y, kRoom, height});
        for (const Row& row : rows) {
            if (&row != rows.data()) {
                put(Piece::Kind::Line, {kLeftEdge, y, kRoom, kRowLine});
                y += kRowLine;
            }
            const std::string behind = row.detail.empty() ? "" : kRowBlank + (kWeak + row.detail);
            put(Piece::Kind::Text, {kLeftEdge + kRowMargin, y, row_room(row), row_height}, row.name + behind, row.font);
            if (!row.button.label.empty())
                put(Piece::Kind::SmallButton,
                    {kRightEdge - kRowMargin - kSmallButtonWidth, y + (row_height - kSmallButtonHeight) / 2, kSmallButtonWidth, kSmallButtonHeight}, row.button.label,
                    kSmallFont, row.button.command);
            y += row_height;
        }
    }

    void tick(const Tick& tick) {
        const float y = next(kSmallButtonHeight), behind = kTickWidth + 2 * kRowMargin;
        put(Piece::Kind::SmallButton, {kLeftEdge, y, kTickWidth, kSmallButtonHeight}, tick.on ? "X" : " ", kSmallFont, tick.command);
        put(Piece::Kind::Text, {kLeftEdge + behind, y, kRoom - behind, kSmallButtonHeight}, tick.label, kSmallFont);
    }

    void numbers() {
        for (int row = 0; row < 4; row++) {
            Button keys[3];
            for (int i = 0; i < 3; i++) keys[i] = key(kKeys[row * 3 + i]);
            buttons(keys, 3, kKeyWidth, kKeyHeight, kButtonFont);
        }
    }

    void letters(bool capitals) {
        constexpr float kWide = 2 * kLetterWidth + kSpacing;
        for (int row = 0; row < kLetterRows; row++) {
            const bool signs = row == kLetterRows - 1;
            const int count = signs ? kSignsInARow : kLettersInARow;
            Button keys[kLettersInARow];
            for (int i = 0; i < count; i++) {
                const Letter& letter = kLetters[row * kLettersInARow + i];
                const char* const written = capitals ? letter.capital : letter.small;
                keys[i] = {written, {Command::What::Letter, 0, written}};
            }
            buttons(keys, count, signs ? kWide : kLetterWidth, kLetterHeight, kButtonFont);
        }
        const Button below[] = {key(Command::kShift), {"Space", {Command::What::Letter, 0, " "}}, key(Command::kDelete)};
        buttons(below, 3, kWide, kLetterHeight, kButtonFont);
    }

private:
    static Button key(int number) { return {key_label(number), {Command::What::Key, number, {}}}; }

    Layout& layout_;
    float y_ = kInset + float(kTop);
    int parts_ = 0;
};

}  // namespace

Layout lay_out(const View& v) {
    Layout layout;
    {
        Column column(layout);
        column.text(v.title, kTitleFont, false, v.title_lines);
        column.text(v.info, kSmallFont, true, v.info_lines);
        if (!v.hidden.empty()) column.rows(v.hidden, kTightRowHeight);
        if (!v.buttons.empty()) column.gap();
        for (const Button& b : v.buttons) column.buttons(&b, 1, kButtonWidth, kButtonHeight, kButtonFont);
        if (!v.heading.empty() || !v.rows.empty() || !v.background.empty()) column.gap();
        column.text(v.heading, kSmallFont, true);
        if (!v.rows.empty()) column.rows(v.rows, v.row_height);
        column.text(v.background, kSmallFont, true);
        if (!v.entry.empty()) {
            const float height = kEntryFont * kLineHeight;
            column.put(Piece::Kind::Text, {kLeftEdge, column.next(height), kRoom, height}, v.entry, v.entry_size);
        }
        if (v.keys == View::Keys::Numbers) column.numbers();
        if (v.keys == View::Keys::Letters) column.letters(v.capitals);
        if (!v.foot.empty()) {
            column.gap();
            column.buttons(v.foot.data(), int(v.foot.size()), kFootWidth, kFootHeight, kButtonFont);
        }
        if (!v.tick.label.empty()) {
            column.gap();
            column.tick(v.tick);
        }
    }
    return layout;
}

float height(const View& view) { return lay_out(view).height; }

}  // namespace coop::panel
