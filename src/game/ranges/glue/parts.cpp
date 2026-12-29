#include "game/ranges/glue/parts.hpp"

#include "base/log.hpp"

namespace coop::ranges::glue {

void Parts::look() {
    each([](Part& p) {
        if (p.feature.on() || p.told) return;
        p.told = true;
        COOP_WARN("ranges: without %s until %s", p.title, p.fits ? "the next scene" : "the game has another version");
    });
}

void Parts::start_anew() {
    each([](Part& p) {
        if (p.feature.on() || !p.fits) return;
        p.feature.set_on(true);
        p.told = false;
    });
}

}  // namespace coop::ranges::glue
