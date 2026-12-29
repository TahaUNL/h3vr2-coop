// What somebody uploads from the CHIPs in the hub, everybody has uploaded. The host keeps a list for as long as the game goes
// on: what was uploaded, and by whom. It stands on the run of every world. Every machine compares it with the save of its own
// player when it changes and when he comes into a world, and lets the game write down what is not in there yet. So who is
// loading, comes later or comes back gets it all the same, and what nobody has uploaded is uploaded for nobody.
#pragma once

#include <vector>

#include "game/world/messages.hpp"
#include "rep/replicator.hpp"

namespace coop::world {

class Uploads {
public:
    explicit Uploads(UploadPort& port) : port_(port) {}

    /// The game with the others is over. `goes_on`: only here, and it can begin again.
    void session_ended(bool goes_on);
    /// The registry speaks about this world. `run`: the entity with the list.
    void begin(rep::Replicator&, bool host, rep::EntityId run);
    void leave();

    /// My player has pressed the button. While the host does not listen it waits. `on_chips`: everything that is on the CHIPs, as far as the page has read them.
    /// `new_for_me`: what the button uploads for him. Both, because the page may still be reading.
    void pressed(std::span<const u16> on_chips, std::span<const u16> new_for_me);
    /// Host, from inside receive(): somebody else has.
    void told(Bytes, rep::PeerId who);
    /// Host: somebody else can get his number.
    void peer_left(rep::PeerId);
    // client
    void changed(const rep::Entity&);
    /// What was on its way to the host is lost.
    void repaired();

    /// `out`: my player can see and read something.
    void update(double now, bool out);

    /// What the host knows of is in my player's save, and he knows of all that my player has uploaded.
    bool at_rest() const { return !registry_ || (!news_ && !compare_ && mine_.empty()); }
    size_t size() const;

    /// Of the list, and in one event. The game has some hundred items that can be on a CHIP.
    static constexpr size_t kMost = 1000;

private:
    void add(rep::PeerId who, std::span<const u16> items);
    bool listed(u16 item) const;
    void hear();
    void say(double now);
    void take(double now);
    rep::PeerId uploaded_by(std::span<const u16> items) const;

    UploadPort& port_;
    rep::Replicator* registry_ = nullptr;
    rep::EntityId run_ = rep::kNoEntity;
    bool host_ = false;
    std::vector<UploadGroup> list_;
    std::vector<u16> mine_;         // client: my player's that are not in the list yet
    double say_again_ = 0;
    bool news_ = false;             // host: the list is to be written down. Client: to be read
    bool compare_ = false;          // with the save
    double again_ = 0;              // not before: the last time it could not be done
    double pause_ = 0;
    std::vector<u16> all_, missing_, offered_;
    std::vector<u8> bytes_;
};

}  // namespace coop::world
