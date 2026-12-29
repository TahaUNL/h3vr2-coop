// Name and health above the head of another player. Made of parts of my wrist menu, so it has the letters and the colours
// of the game (map 11, 3.4).
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "base/letters.hpp"
#include "base/math.hpp"
#include "game/bodies/glue/workshop.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Image;
struct TMP_Text;
struct Transform;
}  // namespace game

namespace coop::bodies {
struct Tag;
}

namespace coop::bodies::glue {

class NameTag {
public:
    /// Throws when my wrist menu lacks a part.
    explicit NameTag(Workshop&);
    NameTag(const NameTag&) = delete;
    NameTag& operator=(const NameTag&) = delete;

    /// No tag: it is not seen. No name: the one that stands there stays. No ink: the colour in which the menu writes.
    void show(std::string_view name, letters::Shapes shapes, const std::optional<Color>& ink, const Tag*);

private:
    Own root_;
    il2::Handle<::game::Transform> place_;
    il2::Handle<::game::TMP_Text> name_, state_;
    il2::Handle<::game::Image> bar_;
    float empty_ = 0, full_ = 1;  // PlayerHealthDisplay.fillMinMax
    std::string shown_name_;
    letters::Shapes shown_shapes_ = letters::Shapes::Unsaid;
    Color menu_ink_, shown_ink_;
    std::string_view shown_state_;
    float shown_fill_ = -1;
    bool on_ = false;
};

}  // namespace coop::bodies::glue
