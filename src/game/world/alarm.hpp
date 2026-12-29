// The alarm of a level: one for all. Whoever trips it on a client asks the host; the host's game runs it, and
// the state of the kRun entity says since when, where and how long. The clients' games show it: sound, lights,
// turrets, score. Only the host's game sends reinforcements and knows when it is over.
#pragma once

#include "game/world/messages.hpp"
#include "rep/replicator.hpp"

namespace coop::world {

class Alarm {
public:
    explicit Alarm(AlarmPort& port) : port_(port) {}

    void begin(rep::Replicator&, bool host);
    /// `standing`: a client's game gets the running alarm back and ends it itself.
    void leave(bool standing);

    /// The game of this machine is about to start an alarm; its hook asks for every single call, ours included.
    /// False: it must not. Either the host has been asked instead, or it only happens because something that
    /// another player has done is shown here (a chip comes out of its socket), and he has asked himself.
    bool may_start(bool has_position, Vec3 position, double now);
    /// Host: `who` asks for it.
    void asked(const AlarmAsk&, rep::PeerId who);

    void update(double now);  // clients: do as the host says. Host: do what was asked
    void late(double now);    // host: tell

private:
    rep::Entity* run();
    void note(u32 alarms);
    static bool same(const AlarmState&, const AlarmState&);

    AlarmPort& port_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    bool calling_ = false;  // the call that the hook sees is ours
    rep::EntityId run_ = rep::kNoEntity;
    double asked_at_ = -1e9;
    AlarmAsk waiting_;
    rep::PeerId asked_by_ = rep::kNoPeer;
    rep::PeerId cause_ = rep::kHost;  // host: of the alert that the game has accepted last
    u32 started_ = 0;    // host: the game's number of the last alert
    bool known_ = false;
    AlarmState told_;    // host: in the registry
    u32 shown_ = 0;      // client: number of the alert that our game shows
    bool noted_ = false;  // AlarmPort::note_alarm()
};

}  // namespace coop::world
