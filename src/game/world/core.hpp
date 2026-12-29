// All decisions of this feature behind one door: the module forwards the callbacks of mod::Module and its
// hooks, and gives the game's side as a Port.
//
// A level is surveyed when it stands, with or without a session. The host puts what he has found into the
// registry before anybody can enter; a client compares it with his own, takes over the names, and from then
// on everything follows the registry.
#pragma once

#include <array>

#include "game/world/airlock.hpp"
#include "game/world/alarm.hpp"
#include "game/world/moved.hpp"
#include "game/world/props.hpp"
#include "game/world/stock.hpp"
#include "game/world/uploads.hpp"
#include "game/world/vending.hpp"

namespace coop::world {

class World {
public:
    explicit World(Port& port);
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // ---- the scene
    /// It is complete, and these are its things. `generated`: by the level generator. `again`: my player has gone on in it while this
    /// feature was switched off.
    void level_stands(Survey, bool hub, bool generated, bool again = false);
    /// The last moment before it goes, or before this feature stops.
    void level_goes();
    const Survey& survey() const { return survey_; }

    // ---- the session: see mod::Module and rep::Listener
    void session_started(rep::Replicator&);
    /// `goes_on`: only this feature stops, and the others play on.
    void session_ended(bool goes_on = false);
    void world_opened();
    void spawned(rep::Entity&);
    void despawned(rep::Entity&);
    void owner_changed(rep::Entity&);
    void state_changed(rep::Entity&, rep::FieldId);
    void streamed(rep::Entity&, rep::FieldId);
    void event(rep::EventKind, Bytes, rep::PeerId from);
    bool approve(rep::PeerId who, std::span<rep::Entity* const>) const;
    void refused(std::span<rep::Entity* const>);
    void resynced();
    void peer_left(rep::PeerId);
    void peer_silent(rep::PeerId, bool silent);

    // ---- frame
    struct Moment {
        double now = 0;
        float dt = 0;
        bool black = false;
        bool steady = true;  // the scene stands and is not about to go
        bool out = true;     // my player has come out of his tube and can do something
    };
    void update(const Moment&);
    void late(const Moment&);

    // ---- hooks
    /// SecuritySystem.Alert is called, by whomever. False: do not let it run.
    bool may_start_alarm(bool has_position, Vec3 position) { return alarm_.may_start(has_position, position, now_); }
    /// My player presses the button of the front door. False: it does not open.
    bool may_open_airlock(int airlock) const { return !entered_ || airlocks_.may_open(airlock, registry_->self(), now_); }
    bool past_airlock() const { return airlocks_.past(); }
    /// My player has scanned this.
    void scanned(std::string_view ref_id);

    // ---- vending machines, by their number
    /// The registry speaks about this level.
    bool shared() const { return entered_; }
    /// Lid and tray of this one go by what all have said.
    bool vending_shared(int machine) const { return entered_ && vending_.shared(machine); }
    /// Where they belong. False: the machine is my player's own.
    bool vending_doors(int machine, Vending::Doors& out) const { return entered_ && vending_.doors(machine, out); }
    /// For the log: by what they go.
    std::string why_there(int machine) const { return vending_.why(machine); }
    /// My player has bought something at this one, and it is there.
    void bought(int machine) { vending_.bought(machine); }
    void came(int machine) { vending_.came(machine); }
    /// Its screen has come on, or can follow again.
    void woken(int machine) {
        if (entered_) props_.wake(machine);
    }
    /// My player has pressed "Upload": see Uploads.
    void uploaded(std::span<const u16> on_chips, std::span<const u16> new_for_me) {
        if (registry_) uploads_.pressed(on_chips, new_for_me);
    }

    // ---- parts of items that behave like things of the level: steel targets, the plates of a spinner. They
    // are known as long as the real object of the item is here.
    /// Another number: all parts are forgotten, and those that are here have to be added again. 0: not now.
    u32 visit() const { return entered_ ? visit_ : 0; }
    /// The object is here. `numbers`: how the port will be asked about them, in the same order, from the next
    /// update() on; -1: not at all.
    void add_parts(rep::EntityId item, std::span<const Found> parts, std::vector<int>& numbers);
    /// It is not here any more, or it is going to be replaced. What has become of its parts stays known.
    void remove_parts(rep::EntityId item);

    // ---- answers: world.hpp
    bool ready() const;
    Level level() const;
    Level level_of(rep::PeerId p) const { return p < levels_.size() ? levels_[p] : Level::Unknown; }
    bool level_ready() const;
    Key key_of(int thing) const { return thing >= 0 && size_t(thing) < keys_.size() ? keys_[size_t(thing)] : 0; }
    int thing_of(Key) const;
    /// -1: this entity stands for nothing here.
    int thing_of(rep::EntityId) const;
    rep::EntityId entity_of(int thing) const { return thing >= 0 && thing < props_.size() ? props_.thing(thing).entity : rep::kNoEntity; }
    rep::EntityId entity_for(Key);
    /// By number. A client takes over the host's when he comes in: visit() has changed then.
    const std::vector<Key>& keys() const { return keys_; }
    bool propose(Key, u64 value, int which);

    const Props& props() const { return props_; }
    const Moved& moved() const { return moved_; }
    const Stocks& stocks() const { return stocks_; }
    const Uploads& uploads() const { return uploads_; }

private:
    bool host() const { return registry_ && registry_->self() == rep::kHost; }
    void enter_as_host();
    void enter_as_guest();
    void attach(rep::Entity&);
    void begin_stocks();
    void begin_uploads();
    void withdraw();
    void forget_parts_of_gone_items();
    /// The registry no longer speaks about this level. `stays`: my player goes on playing in it.
    void leave(bool stays);

    Port& port_;
    Props props_;
    Moved moved_;
    Alarm alarm_;
    Airlocks airlocks_;
    Stocks stocks_;
    Vending vending_;
    Uploads uploads_;

    rep::Replicator* registry_ = nullptr;
    u32 session_ = 0;  // the number of the last registry: the game with the others goes on when this feature begins again with it
    double now_ = 0;

    bool stands_ = false;
    bool generated_ = false;
    bool hub_ = false;
    Survey survey_;             // numbers as the port knows them
    Survey listed_;             // those that are compared
    std::vector<int> numbers_;  // of listed_ in survey_
    std::vector<Key> keys_;     // by number

    bool entered_ = false;      // the registry speaks about this level, and we follow
    u32 visit_ = 0;
    struct Part {
        rep::EntityId item;
        Key key;
        int thing;  // -1: its object is not here
    };
    std::vector<Part> parts_;
    rep::WorldId world_ = 0;    // the one that was entered or found to be different
    Level verdict_ = Level::Unknown;
    double entered_at_ = 0;
    bool again_ = false;         // client: my player has gone on in this level without a list of the host
    double waiting_since_ = -1;  // client: in the world, but without the host's list
    double try_again_ = 0;       // host: the registry has not taken the list
    std::array<Level, size_t(rep::kMaxPeers)> levels_{};
};

}  // namespace coop::world
