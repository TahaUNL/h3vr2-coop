#include "game/scene/sign.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"
#include "game/panel/text.hpp"
#include "game/run/deaths.hpp"

namespace coop::scene {

namespace {

constexpr float kLineHeight = 1.3f;  // of the font of this sign, in parts of the size of the letters

Sign::Line fine(const std::string& text) { return {COOP_MUT("the_sign_runs_over_its_board") ? text : panel::fit(text, Sign::kRoom, Sign::kFine), Sign::kFine}; }
Sign::Line plain(const std::string& text) {
    return panel::width(text, Sign::kPlain) <= Sign::kRoom || COOP_MUT("the_sign_runs_over_its_board") ? Sign::Line{text, Sign::kPlain} : fine(text);
}

}  // namespace

int Sign::seconds() const { return there() && !death.out ? int(std::ceil(std::min(death.back_in, 1e6))) : -1; }

std::vector<Sign::Line> Sign::lines() const {
    const std::string cost = price < 0 ? "   " + std::to_string(price) + " points" : "";
    if (death.out) {
        std::vector<Line> all{{"YOU ARE OUT", kHeading}, fine(std::string(run::until(death.last)) + cost)};
        if (!watched.empty()) all.insert(all.end(), {plain("You watch " + panel::plain(watched)), fine("B or Y: the next player")});
        if (host) all.push_back(fine("You host: keep your headset on"));
        return all;
    }
    const std::string which = death.number > 0 ? "(" + std::to_string(death.number) + " of " + std::to_string(death.of) + ")" : "";
    const bool last_one = death.number > 0 && death.number == death.of;
    std::string names;  // each for itself: one that is written from the right would turn the whole list round
    for (const std::string& name : up) names += (names.empty() ? "" : ", ") + panel::plain(name);
    return {{"YOU DIED", kHeading, which},
            plain(seconds() > 0 ? "Back in " + std::to_string(seconds()) + cost : "Up you get"),
            plain(last_one ? "The next time you are out" : up.empty() ? "The others are on their way" : "Still up: " + names)};
}

std::string Sign::text() const {
    const auto small = [](const std::string& text, float size) { return "<size=" + std::to_string(int(std::lround(100 * size / kHeading))) + "%>" + text + "</size>"; };
    std::string text;
    for (const Line& line : lines()) {
        if (!text.empty()) text += '\n';
        text += line.size == kHeading ? line.text : small(line.text, line.size);
        if (!line.aside.empty()) text += " " + small(line.aside, kFine);
    }
    return text;
}

float Sign::height() const {
    float height = 0;
    for (const Line& line : lines()) height += kLineHeight * line.size;
    return height;
}

}  // namespace coop::scene
