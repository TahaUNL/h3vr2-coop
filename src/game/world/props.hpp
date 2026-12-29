// One loop for all things of the level: notice what the game changes here, tell it to the others, and make the
// things here look as the registry says.
//
// The host's things are the truth. What his game changes he writes into the registry. A client keeps what his
// own game has changed, tells the host ("wish") and does not touch that value until the host has answered;
// the host does the same to his own thing and writes what came of it. Whatever differs from the registry
// without a wish under way is made equal: a door that somebody else has opened, a wish that was refused, a
// level that has just been entered are one case.
#pragma once

#include <functional>
#include <unordered_map>
#include <vector>

#include "base/mutation.hpp"
#include "game/world/messages.hpp"
#include "rep/replicator.hpp"

namespace coop::world {

class Props {
public:
    struct Value {
        u64 seen = 0;     // what the object said when we last looked
        u64 built = 0;    // what the host's said when his level was built
        u64 truth = 0;    // what the registry says; `built` as long as it says nothing. Of all players for a
                          // value where everybody has a part; `seen` is then our own
        u32 asked = 0;    // number of the message with our last wish for it; 0: none, or answered
        u8 tries = 0;     // to make it equal, in vain
        bool shared = false;
        bool never = false;   // the object cannot do it. Until the registry or the object changes
        bool asleep = false;  // it cannot do it now, and nobody waits for it. Until wake()
        bool open = false;    // is in open_
        bool unsent = false;  // host: the registry did not take it
        bool hot = false;     // changes too often to pass everything on; until `again`
        float heat = 0;
        double heated = 0;
        double again = 0;     // not before
        double since = 0;     // asked then
        double missing = 0;   // host: since then the item that belongs into it has not been in it here
    };
    struct Thing {
        Class cls = Class::None;
        Vec3 at;
        Key key = 0;
        rep::EntityId entity = rep::kNoEntity;
        bool there = true;
        bool near = false;
        bool still = false;
        bool fresh = false;  // has come while we play: it is made as it has to be before anybody sees it
        std::array<Value, size_t(kMostValues)> values;
    };

    explicit Props(ThingPort& port) : port_(port) {}

    /// Host: may this wish come true? Asked last, for values that can be refused.
    std::function<bool(int thing, int which, u64 value, rep::PeerId who)> may;
    /// Our part of a value where every player has one (ValueRules::own_part), in the lowest bits.
    std::function<u64(int thing, int which)> own_part;

    // ---- the level
    /// `hub`: only what the players share there.
    void set_level(const Survey&, bool hub);
    void clear();

    // ---- the registry. The level stands.
    void host(rep::Replicator&, const std::vector<Key>& keys, double now);
    /// Client: the names and first values of our things in the host's list, by our numbers. Key 0: he does not
    /// have it, so it is left alone.
    struct Named {
        Key key = 0;
        Values built{};
    };
    /// `again`: he has played in this level before, and the host has not listened for a while.
    void guest(rep::Replicator&, const std::vector<Named>&, bool again, double now);
    /// Everything is as without the registry. What was held back runs again.
    void leave();
    /// Guest, before leave(), when the others play on without this machine: he needs nothing of what everybody has a part in.
    void takes_his_parts_back();

    /// This entity stands for a thing of ours: from now on it says what the thing has to look like.
    /// False: we have no such thing.
    bool attach(rep::Entity&);
    /// It has ended. What it has said last stays: the thing is about to go too.
    void detach(const rep::Entity&);
    void changed(const rep::Entity&, rep::FieldId);
    /// Host, from inside receive(): kept until update().
    void wished(rep::PeerId from, u32 number, Reader wishes);
    void answered(u32 number);
    /// The registry was replaced, and what was under way is lost. Before the entities are attached again.
    void repaired();

    // ---- things that come and go with an item. Only while there is a registry; leave() forgets them.
    /// Its number until remove(). `now`: the values it has. The port is not asked about it before update().
    int add(const Found& now, Key);
    void remove(int thing);

    // ---- frame
    void update(double now, bool black);
    void late(double now, float dt);
    /// Guest: his player is out of his tube. What has changed here before that was the level itself, which was
    /// still putting its things in place.
    void player_is_out() { player_out_ = true; }

    // ---- answers
    int size() const { return int(things_.size()); }
    const Thing& thing(int i) const { return things_[size_t(i)]; }
    int find(Key) const;  // -1: none
    /// Nothing is left of what was different when we entered, except what cannot be changed.
    bool settled() const { return settled_; }
    /// Everything here is as the registry says, and nothing is under way.
    bool at_rest() const { return open_.empty() && wishes_.empty() && told_.empty(); }
    /// Host: makes one if there is none.
    rep::EntityId entity_for(int thing);
    /// As if the game had done it here: at once, and the others hear of it.
    bool act(int thing, int which, u64 value);
    /// Our part of a value of this thing (own_part) is another one now. The others hear of it in this frame, however far away my player is: late() looks at what is far from him
    /// only now and then.
    void part_changed(int thing);
    /// What has answered with Applied::Asleep can do it now.
    void wake(int thing);
    /// What counts for everybody, as far as this machine can know: my player's own deed while it is on its way, else what the
    /// registry says, also when the object here cannot follow.
    u64 believed(int thing, int which) const;
    /// Nothing is heard of this player. Host: what is not to wait for him is over (ValueRules::stays). Client: nobody is impatient.
    void silent(rep::PeerId, bool silent);
    /// He has left, or is given up. Host: he is nowhere.
    void left(rep::PeerId);

    struct Counters {
        u32 wishes = 0;          // client: sent
        u32 wishes_refused = 0;  // client: the registry says something else after the answer
        u32 handled = 0;         // host: wishes that were decided
        u32 applied = 0;         // changes made here, on behalf of the registry or of others
        u32 gave_up = 0, impatient = 0, hot = 0;
    };
    const Counters& counters() const { return counters_; }

private:
    struct Spot {
        int thing;
        int which;
    };
    struct Message {
        rep::PeerId from;
        u32 number;
        std::vector<Wish> wishes;
    };
    /// Host: a wish for a thing that is not here yet.
    struct Early {
        rep::PeerId from;
        Wish wish;
        double until;
    };

    bool running() { return registry_ && (port_.standing() || COOP_MUT("reads_a_scene_that_has_gone")); }
    const ValueRules& rules(const Spot& s) const { return rules_of(things_[size_t(s.thing)].cls).values[size_t(s.which)]; }
    Value& value(const Spot& s) { return things_[size_t(s.thing)].values[size_t(s.which)]; }
    const Value& value(const Spot& s) const { return things_[size_t(s.thing)].values[size_t(s.which)]; }
    void bind(rep::Replicator&, bool host, double now);
    void open(const Spot&);
    void look(int thing, bool ours);
    void look_at_all(bool ours);
    void changed_here(const Spot&);
    void publish(const Spot&, u64 value);
    void wish(const Spot&);
    void send_wishes();
    void welcome();
    void handle_messages();
    bool handle(const Wish&, rep::PeerId from);
    void take(const rep::Entity&, rep::FieldId);
    void take_away_parts_of(rep::PeerId, bool all);
    void decide(int thing, int which, u64 value, rep::PeerId who);
    void follow(bool instantly);
    u64 ours(const Spot&) const;
    bool equal(const Spot&) const;
    bool due(const Spot&) const;
    bool at_rest(const Spot&) const;
    Applied make(const Spot&, u64 value, const How&, bool mine = false);

    ThingPort& port_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    rep::PeerId self_ = rep::kHost;
    bool settled_ = false;
    bool player_out_ = false;
    bool host_silent_ = false;
    double now_ = 0;
    u32 number_ = 0;  // of the last message
    std::vector<Thing> things_;
    size_t surveyed_ = 0;  // the others have come later
    std::vector<int> free_;
    std::vector<int> arrived_;  // added since the last update()
    std::vector<Early> early_;
    std::unordered_map<Key, int> by_key_;
    std::vector<int> near_;
    size_t next_ = 0;  // the one to look at next
    std::vector<Spot> open_, due_, wishes_;
    std::vector<Message> told_;
    std::vector<u8> buffer_;
    Counters counters_;
};

}  // namespace coop::world
