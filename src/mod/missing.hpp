// What does not take part in the game because its feature is off on one of the headsets, and who reads that. With somebody whose items are off nobody shares a gun: the others see none of his and he
// none of theirs, and nothing in the scene says why. So all of them read it, in one sentence with what to do about it: when a game begins, and again whenever somebody comes in; not more often. What has
// crashed the last run is told in the first scene, also to who is alone. A headset that is taken off stops the frames of the game: what was said shortly before that is said again when it is put on.
//
// Knows nothing of the network and the game. Each machine says to the others what is off on it (game::kMissing).
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/letters.hpp"
#include "base/types.hpp"
#include "rep/types.hpp"

namespace coop::mod {

/// Features as bits, in an order that all machines have in common.
struct Lacks {
    u16 off = 0;
    u16 for_good = 0;  // of these: nobody can turn them on before the next start
    friend bool operator==(const Lacks&, const Lacks&) = default;
};
/// 0 for a feature that only its own player would miss.
u16 missed_by_others(std::string_view feature);

struct Sentence {
    std::string title, text;
};
/// `name`: of the player on whose headset it is; empty: this one.
Sentence not_shared(const Lacks& lacks, std::string_view name, letters::Shapes shapes = letters::Shapes::Unsaid);
inline Sentence not_shared(const Lacks& lacks, const letters::Name& name) { return not_shared(lacks, name.text, name.shapes); }
Sentence has_crashed(std::string_view feature);

class Missing {
public:
    class Port {
    public:
        /// What is off here now.
        virtual Lacks mine() = 0;
        /// This feature has crashed the last run, and is still off.
        virtual bool off_after_a_crash(const std::string& feature) = 0;
        virtual rep::PeerId self() = 0;
        /// Of every number, this machine included.
        virtual rep::PeerPhase phase(rep::PeerId) = 0;
        virtual letters::Name name(rep::PeerId) = 0;
        /// To somebody else who is in the world.
        virtual void send(rep::PeerId to, Bytes) = 0;
        virtual void tell(const Sentence&) = 0;

    protected:
        ~Port() = default;
    };
    explicit Missing(Port& port) : port_(port) {}

    /// In the first scene of this run: these have crashed the last one and are off.
    void first_scene(std::vector<std::string> crashed, double now);
    void game_begins(double now);
    void game_ends();
    /// Everybody comes into it in his own time. What was said in the last moment of the one before can have reached nobody.
    void world_opens();
    /// He has left, and somebody else can get his number, also while I load.
    void gone(rep::PeerId);
    /// Every frame, also without a game.
    void update(double now);
    void heard(rep::PeerId from, Bytes bytes, double now);
    /// There was no frame from then on until now.
    void stood_still(double since, double now);

private:
    void tell(const Sentence& s, double now);
    void say(rep::PeerId to, bool all, const Lacks& mine);
    void say_again(double now);

    Port& port_;
    std::vector<std::string> crashed_;
    bool in_game_ = false;
    std::array<bool, rep::kMaxPeers> here_{};    // has come into the world, and all have read what is not shared since
    std::array<Lacks, rep::kMaxPeers> theirs_{};
    std::array<std::optional<Lacks>, rep::kMaxPeers> said_{};  // of mine each of them has heard this in this world
    double told_at_ = -1e9, looks_at_ = -1e9;    // the last sentence; from then on he has the headset on and looks
    bool again_ = false;                         // nobody can have read it
};

}  // namespace coop::mod
