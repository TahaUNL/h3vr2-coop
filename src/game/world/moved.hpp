// Things that a hand moves: levers and the lids of crates.
//
// Their entities are there from the start. Whoever takes hold of one owns it from that moment, and his
// machine says where it is; for the others it moves by itself. After he has let go he goes on until it lies
// still. The next hand claims it, and the host does not take it out of somebody's hand.
//
// Crates are made by the host's level. The others build an empty one for each entity; when its lid has been up,
// the loot appears at the host and reaches everybody as items.
#pragma once

#include <algorithm>
#include <vector>

#include "game/world/messages.hpp"
#include "rep/replicator.hpp"

namespace coop::world {

/// A place between 0 and 1 in a track: it never goes further than the last one that was heard of.
struct Along {
    float at = 0;
};
inline Along blend(const rep::Stretch<Along>& s) { return {lerp(s.a.at, s.b.at, std::min(s.u, 1.0f))}; }

class Moved {
public:
    Moved(HandPort& hands, CratePort& crates) : hands_(hands), crates_(crates) {}

    /// Host: levers by their number and entity, crates by their number.
    struct Lever {
        int thing;
        Vec3 at;
        rep::EntityId entity;
    };
    void host(rep::Replicator&, const std::vector<Lever>& levers, const std::vector<int>& crates);
    /// Client. `first_crate`: numbers from here on are free for crates.
    void guest(rep::Replicator&, int first_crate);
    /// `standing`: the objects are still there and get back what was borrowed. `stays`: the level even goes on
    /// without the registry, so the crates that we have built for it have to go. Otherwise they stay until the
    /// scene goes, or until we follow the registry in it once more.
    void leave(bool standing, bool stays);
    /// The scene has gone with everything in it.
    void forget() { left_.clear(); }
    /// The registry was replaced. Before the entities are attached again.
    void repaired();

    /// Client: this lever, or a crate that has to be built.
    void attach_lever(int thing, Vec3 at, rep::Entity&);
    void attach_crate(rep::Entity&);
    void detach(rep::Entity&);
    void state_changed(const rep::Entity&);
    void streamed(const rep::Entity&, rep::FieldId);
    void owner_changed(const rep::Entity&);

    /// Host: may this one be taken by `who`?
    bool approve(rep::PeerId who, const rep::Entity&) const;

    /// What others do is shown.
    void update(double now, float dt, bool black);
    /// What has happened here is noticed. What is far from my player's head and at rest is looked at now and then.
    void late(double now, Vec3 head);

    /// Every crate stands.
    bool complete() const;
    /// Nobody holds anything here and nothing moves.
    bool at_rest() const;

    struct Handle {
        int number = -1;
        rep::EntityId entity = rep::kNoEntity;
        Vec3 at;
        bool crate = false;
        bool there = false;       // its object stands
        bool was_ours = false;    // at the end of the last frame
        bool driven = false;      // we move it for somebody else
        bool loot_out = false;
        bool hand_off = false;    // our hand has to let go of it before it can take it again
        Hand said;                // the last state, ours or his
        u16 sent = 0;             // what the stream says, when it is ours
        float due = 0;            // where it belongs, when it is not ours: at the last update() that has looked
        float shown = 0;          // where we have driven it
        float last = 0;           // where it was in the last frame while it was ours
        double still_since = 0;
        double awake_until = 0;   // something is or was going on with it
        bool news = true;         // from the registry, since the last update(). Then the time is not known: a
                                  // scene can have been loading for long
        double not_before = 0;    // the next claim without a hand
        rep::Track<Along> track;
    };
    const std::vector<Handle>& handles() const { return handles_; }
    const Handle* find(int number) const;

private:
    Handle& add(int number, rep::Entity&, Vec3 at, bool crate);
    Handle* of(const rep::Entity&);
    void hear(Handle&, const rep::Entity&);
    rep::FieldId state_field(const Handle& h) const { return h.crate ? rep::FieldId(game::crate_state::kPlace) : value_field(0); }
    rep::FieldId stream_field(const Handle& h) const { return h.crate ? rep::FieldId(game::crate_stream::kLid) : rep::FieldId(game::prop_stream::kMoving); }
    float wanted(Handle&, const rep::Entity&);
    void own(Handle&, rep::Entity&, bool held);
    bool rests(const Handle& h) const { return h.there && !h.driven && now_ > h.awake_until; }

    HandPort& hands_;
    CratePort& crates_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    double now_ = 0;
    u32 frame_ = 0;
    int next_crate_ = 0;
    std::vector<Handle> handles_;
    std::vector<int> left_;  // crates that we have built and that stand around without a handle
};

}  // namespace coop::world
