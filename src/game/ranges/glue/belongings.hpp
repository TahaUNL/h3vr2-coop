// What the courses of the practical range have given out or are about to replace, and the lessons of the certification
// range. Functions throw when the game does.
#pragma once

#include <functional>
#include <unordered_map>
#include <vector>

#include "game/ranges/rules.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct PracticalShootingChallenge;
struct SL_Lesson;
struct SL_Manager;
}  // namespace game

namespace coop::ranges::glue {

class Belongings {
public:
    /// Guns, magazines and attachments of my player: the kinds that the game's own sweep looks for. And what else he has in his hands:
    /// the game writes that down too, and gives it back without taking the first one out of the hand.
    void carried(std::vector<ThingId>& out);
    /// The same three kinds, his own, where nobody has them.
    void lying_about(std::vector<ThingId>& out, const std::function<bool(Vec3)>& here);
    /// He has a gun on him.
    bool armed();
    /// The same, and what else the kit of this course has put on him, which the game notes down itself.
    std::vector<ThingId> after_kit(::game::PracticalShootingChallenge*);
    void destroy(ThingId);
    void forget() { things_.clear(); }

private:
    ThingId name(::game::GameObject*);

    std::unordered_map<ThingId, il2::Handle<::game::GameObject>> things_;
    ThingId last_ = 0;
};

class Lessons {
public:
    /// They are part of one scene only.
    void scene_ready();
    void forget() { manager_.reset(); }

    bool runs();
    void end();
    /// This one was started and its object still stands: it may have come to its end by itself.
    static bool begun(::game::SL_Lesson*);

private:
    il2::Handle<::game::SL_Manager> manager_;
};

}  // namespace coop::ranges::glue
