// What a puppet wears. An enemy's pieces are the game's own prefabs, put on with the game's own call, so that a helmet
// stops bullets and hides the head like on every sosig. What is fixed to a link hangs below it as a plain child: joined with
// the game's Affix both would be one body for the physics, and moving the link would move something else. A player wears
// copies of the hard parts that are only drawn, because his armour is reckoned by his own game.
#pragma once

#include "il2/runtime.hpp"

#include <memory>
#include <span>
#include <vector>

#include "game/content.hpp"
#include "game/ghost/ghost.hpp"
#include "game/puppet/glue/clone.hpp"

namespace game {
struct SosigWearable;
}

namespace coop::puppet::glue {

class Clothes {
public:
    explicit Clothes(Clone& body) : body_(body) {}
    /// The pieces go with the body, not before it: the prefabs have to stay until then.
    ~Clothes() = default;
    Clothes(const Clothes&) = delete;
    Clothes& operator=(const Clothes&) = delete;

    void want(std::span<const u16> items);
    /// One piece on or off. True: nothing waits. A piece that cannot be worn is left out.
    bool step();
    /// The hard parts that are only drawn are seen or not. The rest belongs to the body.
    void show(bool);
    /// Null: it is not on, or only drawn.
    ::game::GameObject* object(size_t index) const;

private:
    /// A part of a piece that is not drawn while something is worn in that slot of a player.
    struct Covered {
        il2::Handle<::game::GameObject> part;
        int by_slot = 0;
    };
    struct Piece {
        u16 item = content::kNone;
        bool asked = false;    // for its prefab
        bool settled = false;  // it is on, or it will never be
        int slot = -1;         // of a player, in which it is on
        content::Prefab prefab;
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::SosigWearable> worn;
        std::vector<Covered> covered;
        std::unique_ptr<ghost::StaticGhost> ghost;
    };

    enum class Fit : u8 { Waits, On, Never };
    /// Players have no profile, and wear other things.
    bool enemys() const { return !body_.spec().profile.empty(); }
    Fit put_on(Piece&);
    Fit wear(Piece&, ::game::GameObject* prefab);
    Fit hang_ghost(Piece&);
    void take_off(Piece&);
    void cover();

    Clone& body_;
    std::vector<Piece> pieces_, old_;
    bool settings_ = false;  // new pieces do not know yet whether the player wants to see blood
    bool changed_ = false;   // and what they cover
};

}  // namespace coop::puppet::glue
