#include "game/panel/view_model.hpp"

namespace coop::panel {

const char* key_label(int key) {
    static constexpr const char* labels[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ". :", "Del", "Shift"};
    return key >= 0 && key <= Command::kShift ? labels[key] : "";
}

float row_room(const Row& row) { return kRoom - 2 * kRowMargin - (row.button.label.empty() ? 0 : kSmallButtonWidth + kSpacing); }

}  // namespace coop::panel
