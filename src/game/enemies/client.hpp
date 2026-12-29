// A client's side: gives every enemy and drone of the registry a picture and brings it step by step to what the
// registry says. What the picture shows is remembered here, so each step is done once, whatever arrives how
// often; and what is found when he is first seen is done silently.
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

#include "game/enemies/posture.hpp"
#include "game/enemies/wire.hpp"
#include "game/puppet/marks.hpp"
#include "rep/replicator.hpp"

namespace coop::enemies {

/// The picture of one enemy: a puppet and what hangs on it. It builds itself in small pieces of work.
class EnemyPicture {
public:
    virtual ~EnemyPicture() = default;
    /// Everything is there. Nothing below is called before that.
    virtual bool complete() = 0;
    /// The feature that makes the bodies has been switched off, and this one is gone with it. Nothing is wrong with it.
    virtual bool taken_away() = 0;
    /// A person has gone here by a way of his own. Nothing is wrong either.
    virtual bool lost() { return false; }
    /// Seconds of head start for the work that is left.
    virtual void hurry(float urgency) { (void)urgency; }

    virtual void show() = 0;
    /// All four links in the world; those that have burst are where they would hang. Not called while he does not
    /// move. `jumped`: he has not come here from where he was last.
    virtual void pose(const puppet::Links&, bool jumped) = 0;
    // `loud`: it happens now, with splash and noise. If not, it has been like that for a while.
    virtual void take_off(int piece) = 0;
    /// What is to be seen of him at the beginning, as in Look and Life.
    struct Shows {
        u32 worn = 0;
        u64 growths = 0;
        u8 burst = 0, cut = 0;
        Body body = Body::InControl;
    };
    virtual Shows shows() = 0;
    virtual void lose_growth(int point, bool loud) = 0;
    virtual void wipe() = 0;
    /// `fresh`: somebody else has just struck him there.
    virtual void paint(const puppet::Mark&, bool fresh) = 0;
    /// Rate 0: it stops.
    virtual void bleed(const Wound&) = 0;
    virtual void burst(int link, float force, bool loud) = 0;
    virtual void cut(int link, bool loud) = 0;
    /// A person falls by himself until the first pose() comes, and that can be after he has got up again.
    virtual void body(Body, bool loud) = 0;
    virtual void mood(Mood) = 0;

    // ---- a person: this machine's own game has made him, and moves him as long as he stands by himself
    /// From here on it does so again, until the next pose().
    virtual void own_feet() {}
    /// He is led and stands on his feet all the same: he is dazed. Said again and again; what fell over here has got up by now.
    virtual void stands() {}
    /// Where he is then. False: that link is gone.
    virtual bool link(int, Pose&) { return false; }
    /// Something is gone of him here that the host's still has. True: another one takes his place, and this one is a picture no more.
    virtual bool renew() { return false; }
};

/// The picture of a drone: the real prefab without a will.
class DronePicture {
public:
    virtual ~DronePicture() = default;
    virtual bool complete() = 0;
    virtual void hurry(float urgency) { (void)urgency; }
    virtual void show() = 0;
    virtual void pose(const Pose&) = 0;
    virtual void look(const DroneLife&, bool loud) = 0;
    /// It is destroyed here and now, with everything that belongs to it.
    virtual void destruct(const Pose& where) = 0;
};

/// What the client's side needs from the game and from other features.
class ClientGame {
public:
    /// Null: not now, ask again later. `worn`: the pieces that are on him, bits as in Look. For a person: he does not stand here, and perhaps never will;
    /// asked in every frame.
    virtual std::unique_ptr<EnemyPicture> picture(rep::EntityId, const EnemyInfo&, u32 worn) = 0;
    virtual std::unique_ptr<DronePicture> picture(rep::EntityId, const DroneInfo&) = 0;

    /// He has died just now, by whomever. Called once for each on every machine that has seen it. What he was is
    /// always known, because score, statistics and quests go by it. The picture is null when there was none yet.
    virtual void died(rep::EntityId, const EnemyInfo&, rep::PeerId killer, EnemyPicture*) = 0;
    virtual void died(rep::EntityId, const DroneInfo&, rep::PeerId killer, DronePicture*) = 0;

    /// The item can be seen here. True also for one that will never be.
    virtual bool item_shown(rep::EntityId) = 0;
    /// Which piece of whose clothes my hand is closed around. False: none.
    virtual bool in_hand(int hand, rep::EntityId& enemy, int& piece) = 0;
    /// Which link of whose body my hand is closed around, and where it wants it. False: none.
    virtual bool body_in_hand(int hand, rep::EntityId& enemy, BodyPull& how) = 0;
    /// He does not get it.
    virtual void open_hand(int hand) = 0;
    virtual Vec3 my_eyes() = 0;

    /// Runs the step. False: it has thrown; the error is written down.
    virtual bool attempt(const char* what, void (*step)(void*), void* context) = 0;

protected:
    ~ClientGame() = default;
};

class Client {
public:
    Client(rep::Replicator&, ClientGame&);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    /// Start of every frame of a session, also between two worlds.
    void update(double now);
    /// At the end of a frame with a network tick, when the hands are where they are seen: what they hold of a body, the host pulls there.
    void tell_hands(double now);
    /// The scene goes, and with it everything that was made in it.
    void scene_leaving();

    // ---- from the registry
    void world_opened();
    /// Also when this feature begins in the middle of a session.
    void resynced();
    void spawned(const rep::Entity&);
    void despawned(const rep::Entity&);
    void state_changed(const rep::Entity&, rep::FieldId);
    void streamed(const rep::Entity&, rep::FieldId);

    // ---- for others
    /// Null: he has none yet.
    EnemyPicture* enemy(rep::EntityId) const;
    DronePicture* drone(rep::EntityId) const;
    const EnemyInfo* info_of(rep::EntityId enemy) const;
    /// As shown in this frame. For a drone the link does not matter.
    bool pose_of(rep::EntityId, int link, Pose& out) const;
    /// Seconds between two samples of him, and of what he carries.
    double interval(rep::EntityId enemy) const;
    /// My own hit has painted these on his picture here, and this is how they are sent to the host.
    void painted_here(rep::EntityId enemy, std::span<const puppet::Mark>, double now);
    /// My own hit has broken this growth of his picture here. The host is told.
    void growth_broken(rep::EntityId enemy, int point);

private:
    struct Common;
    struct Enemy;
    struct Drone;
    struct Death {
        rep::EntityId id;
        rep::PeerId killer;
        std::variant<EnemyInfo, DroneInfo> info;  // he can be gone, with his whole world, before it is counted
    };
    template <class Picture>
    struct Old {
        rep::EntityId id;
        bool started;
        std::unique_ptr<Picture> picture;
    };
    struct Grip {
        rep::EntityId enemy = rep::kNoEntity;
        int piece = 0;
        double since = 0;
    };

    template <class F>
    bool attempt(const char* what, F&& f) {
        using Function = std::remove_reference_t<F>;
        return game_.attempt(what, [](void* c) { (*static_cast<Function*>(c))(); },
                             const_cast<void*>(static_cast<const void*>(&f)));
    }
    void read_state(Enemy&, const rep::Entity&, rep::FieldId, bool first);
    void read_state(Drone&, const rep::Entity&, bool first);
    void look(Enemy&, double now, bool last);
    void look(Drone&, double now, bool last);
    void pose(Enemy&);
    bool may_take_him(const Enemy&) const;
    void count_deaths();
    void look_at_hands(double now);

    Enemy* find_enemy(rep::EntityId) const;
    Drone* find_drone(rep::EntityId) const;

    rep::Replicator& registry_;
    ClientGame& game_;
    std::vector<std::unique_ptr<Enemy>> enemies_, ended_enemies_;
    std::vector<std::unique_ptr<Drone>> drones_, ended_drones_;
    std::unordered_map<rep::EntityId, Enemy*> enemy_by_id_;
    std::unordered_map<rep::EntityId, Drone*> drone_by_id_;
    // Of the world before: they stand still until their scene goes.
    std::vector<Old<EnemyPicture>> old_enemies_;
    std::vector<Old<DronePicture>> old_drones_;
    std::vector<Death> deaths_;
    std::array<Grip, 2> grips_{};
    struct Held {
        rep::EntityId enemy = rep::kNoEntity;  // whose body it is, as the host was told
        double near_at = 0;                    // when it was last where my hand wants it
    };
    std::array<Held, 2> bodies_{};
    double hurried_ = 0;
};

}  // namespace coop::enemies
