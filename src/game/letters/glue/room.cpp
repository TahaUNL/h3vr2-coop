// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Unity.TextMeshPro/TMP_FontAsset.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "il2/il2.hpp"

#include "game/letters/letters.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/panel/text.hpp"

namespace coop::letters {

void write_into(::game::TMP_Text* text, std::string_view name, float room) {
    write(text, name);
    if (!il2::alive(text->get_font())) return;  // without one it has no width either
    const float size = text->get_fontSize();
    float real = text->get_preferredWidth();
    if (COOP_MUT("cut_by_the_estimate")) real = panel::width(name, size);
    if (real <= room) return;
    // panel::fit cuts by what it takes a width for: as much more or less as it is wrong about the whole of it.
    for (float cut = room * panel::width(name, size) / real; cut > 0; cut -= size / 8) {
        write(text, panel::fit(name, cut, size));
        if (text->get_preferredWidth() <= room || COOP_MUT("cut_by_the_estimate")) return;
    }
}

}  // namespace coop::letters
