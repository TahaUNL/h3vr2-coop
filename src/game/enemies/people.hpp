// The people one can talk to: merchants, quest givers, somebody locked up in a level. Every machine makes them by itself, because quests, stores and
// talks read them at once and depend on the save of its player. The one of the host is the real one, and the others are shown as he is; while he stands
// by himself each game moves its own. Everybody else comes from the host, so whoever else turns up on a client has slipped through and has to go.
#pragma once

#include <array>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "base/hash.hpp"
#include "base/types.hpp"

namespace coop::enemies {

/// The seed for a person with this NPCIdentity, so that he looks the same on all machines. By it they also know who is meant.
inline i32 seed_of_person(std::string_view identity) {
    return i32(u32(hash64({reinterpret_cast<const u8*>(identity.data()), identity.size()})));
}

/// The four merchants and Canned Meat, by their NPCIdentity. Only the host can harm and kill them (docs/ENEMIES.md, 3b).
inline constexpr std::array<std::string_view, 5> kMerchants{
    "extref://footlong.base/ID_StarterMeat",
    "extref://footlong.base/NPCIdentity/ID_PocketMeat",
    "extref://footlong.base/NPCIdentity/ID_FashionMeat",
    "extref://footlong.base/NPCIdentity/ID_HoardingMeat",
    "extref://footlong.base/ID_CannedMeat",
};
/// `seed`: seed_of_person().
bool is_merchant(i32 seed);

/// Where they look while they keep watch. In the game each of them draws an angle every few seconds, by a chance that is another one on each machine.
/// Here it follows from who he is and what time it is at the host: so they look the same way everywhere, and nobody has to say it.
class Gaze {
public:
    /// Degrees beside the direction of his place, spread as the game does it; never more than `most`.
    float at(i32 seed, double host_time, float most);

private:
    std::unordered_map<i32, i64> last_;  // which of his angles it was
};

/// The body that this machine has made of one of them, at the moment in which it is no picture any more.
struct Borrowed {
    bool touched = false;  // my player has struck him, or something of the host's was done to him
    bool led = false;      // he was moved from outside
    bool dead = false;
    bool gone = false;     // nothing is left of him
};
enum class Afterwards : u8 {
    AsHeIs,
    GoesOn,   // his own game moves him again
    Another,  // one who is alive, whole and dressed takes his place
};
/// `over`: it is not only that nothing more is said about him: the session has ended, or the feature. In the hub everybody has his own people then, as if
/// nobody had been there. A dead one never stays there for a moment: his store would write down that its merchant has died.
Afterwards afterwards(bool hub, bool over, const Borrowed&);

/// Made on this client by the game and not yet judged: who he is (identity, team, behaviour) is written into him
/// only after AIManager.SpawnSosig has returned.
class Strays {
public:
    using Thing = const void*;

    void made(Thing sosig) {
        for (const One& one : waiting_)
            if (one.thing == sosig) return;
        waiting_.push_back({sosig, false});
    }
    void clear() { waiting_.clear(); }
    bool empty() const { return waiting_.empty(); }

    /// Once per frame. `exists(thing)`, `person(thing)`, `remove(thing)`: the last for each that has no business here.
    template <class Exists, class Person, class Remove>
    void judge(Exists&& exists, Person&& person, Remove&& remove) {
        size_t kept = 0;
        for (size_t i = 0; i < waiting_.size(); i++) {
            One one = waiting_[i];
            if (!one.seen) {  // of this very frame: not before the next one
                one.seen = true;
                waiting_[kept++] = one;
            } else if (exists(one.thing) && !person(one.thing)) {
                remove(one.thing);
            }
        }
        waiting_.resize(kept);
    }

private:
    struct One {
        Thing thing;
        bool seen;
    };
    std::vector<One> waiting_;
};

}  // namespace coop::enemies
