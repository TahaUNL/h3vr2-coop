// Where everybody is. All players are in the host's scene: this feature takes them along, lets them arrive
// side by side and says when a scene is ready to be used (docs/SCENES.md). This is all that the other features
// see of it. Everything here works without a session too, and is about this machine unless it says otherwise.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/bytes.hpp"
#include "base/math.hpp"
#include "rep/types.hpp"

namespace coop::mod {
class Module;
}

namespace coop::scene {

enum class Kind : u8 {
    None,        // the game has not begun one yet
    Start,       // start screen, choice of the profile: the mod does nothing here
    Hub,         // every machine runs its own merchants, stores, quests and stash here
    Facility,    // a level of a run
    Scoreboard,  // the results after a level: a scene without floor, tubes and wrist menu
    Sandbox,     // also the proving grounds, and every scene that the mod does not know
    Range,       // challenges and certification
};

/// From the reference id of a SceneDef.
Kind kind_of(std::string_view ref);
/// A range whose challenges have leaderboards.
bool has_board(std::string_view ref);

struct Scene {
    Kind kind = Kind::None;
    std::string ref;  // reference id of its SceneDef; empty: none
    /// Raised for every scene that starts, also when it is the same place again. Another number: Player.I is
    /// another object, and nothing of the old scene lives any more.
    u32 visit = 0;
};

/// The scene that stands here. Between two scenes still the old one.
const Scene& current();

/// The world of the registry that this scene belongs to. 0: none, or a transition is on its way. As long as this is
/// not 0, what is seen in the scene may be written into the registry, and the other way round; when the host opens a
/// new world it is 0 at once, although the old scene still stands for a moment.
rep::WorldId world_here();

/// Between two scenes, or the scene is not finished: a level that is generated, a player who has not come out
/// of his tube yet.
bool loading();
/// A tube or a grinder of the scene has my player. Asks the game itself, so it is right also when nobody has looked on.
bool in_a_machine();
/// The player sees nothing (loading, tube, grinder, death): the time for heavy work. Fills Frame::black.
bool black();

/// Everything that the scene makes by itself is there: in a level generation is done and the loot has been
/// put out. The moment to give props their keys. The world opens for this machine only after the world feature
/// has said that it is done with that.
bool built();

/// The level that stands here was over before my player was in it. His game goes through it in the dark, because there is no other way to the results, and he
/// has not played it.
bool only_passes();

/// This machine is a guest in a level of the host, from the moment it is on its way there until the scene is
/// gone: loot, crates, enemies and alarms come from the host, and what the game makes of these by itself has to
/// be stopped. Never true in the hub, on the host and without a session.
bool blocks_spawns();

/// My player is dead, and his death is the mod's business: from then on until he is on his feet he is not there for the game, for enemies and for the others, and
/// touches nothing. Also while he walks about because he is out until the next level (run::watching()).
bool ghost();

/// The body of this player is not to be drawn: he is not there yet, or the grinder has taken him. While it takes
/// him he is still drawn (his head sinks in the stream); tube, grinder and their sounds belong to this feature.
bool hides_body(rep::PeerId);

/// A tube lets another player out, and he is seen while it does.
struct Birth {
    Pose exit;      // its opening; +z: where he looks
    float out = 0;  // the share of him that has come: 0: nothing, 1: he hangs below it and falls in a moment
};
/// Nothing: none does. He is drawn where he is, unless hides_body().
std::optional<Birth> birth(rep::PeerId);

/// A line for the panel about what this machine is doing or waiting for; empty: nothing special.
std::string_view status();

/// Why nobody can host or join in this moment (start screen, introduction of the game not finished, a scene is
/// loading), as a sentence for the panel. Null: it is possible.
const char* no_session_now();

/// My player is in the middle of a run of his own, alone or as the host: it ends when he joins somebody.
bool in_own_run();
/// … and it is the one that has a note (mod/notes.hpp). As the feature knows it while it is awake.
bool plays_the_noted_run();

/// What my player says about himself to his host: whom he has found of those who can be locked up in a level, and whom the last runs that he has been
/// in have freed (run/people.hpp). Nothing: nobody can be asked at this moment.
std::vector<u8> about();

/// Host: by what this guest has said about himself, he has not found the one of the five whom this flag of a save is about (run/people.hpp), and does not see him in the hub. False also when he has not said anything.
bool has_not_found(rep::PeerId guest, std::string_view flag);

/// My player goes on with a common run from where he stands, out of the `world` of its note (mod/notes.hpp). A sentence when he cannot; empty: he
/// is on his way.
std::string set_out(Bytes world);

/// Following the host, tubes, grinders and the time.
std::unique_ptr<mod::Module> make_module();

}  // namespace coop::scene
