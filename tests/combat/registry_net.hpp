// The battle over the real registry: events about real entities, playback clocks that follow real streams, worlds that
// change, players who come and go.
#pragma once

#include <array>
#include <map>
#include <memory>

#include "carrier.hpp"
#include "game/schema.hpp"
#include "rep/memory_link.hpp"
#include "rep/replicator.hpp"

namespace coop::combat {

inline constexpr rep::KindRules kBattleRules[] = {
    {.kind = game::kPlayer, .name = "player", .anyone_creates = true, .when_owner_leaves = rep::KindRules::Orphan::Despawn},
    {.kind = game::kItem, .name = "item", .anyone_creates = true, .claimable = true},
    {.kind = game::kEnemy, .name = "enemy"},
    {.kind = game::kDrone, .name = "drone"},
};

/// The battle names its things itself; here each name gets a real entity.
class RegistryNet final : public Carrier {
public:
    static constexpr rep::EntityId kGunOf = 3000;  // the gun of player p is kGunOf + p

    RegistryNet(int machines, u64 seed, const rep::Way& way) : machines_(machines), random_(seed ^ 0xC1), net_(seed) {
        net_.now = 100;
        for (rep::Way& w : net_.way) w = way;
        for (int i = 0; i < machines; i++) join(rep::PeerId(i));
    }

    double now() const override { return net_.now; }
    double playback(rep::PeerId me, rep::PeerId of) const override { return nodes_[me].rep->playback(of).time; }
    bool network_tick(rep::PeerId me) const override { return nodes_[me].rep && nodes_[me].rep->network_tick(); }
    bool present(rep::PeerId p) const override {
        const Node& n = nodes_[p];
        return n.rep && n.rep->in_world() && n.rep->world() == nodes_[0].rep->world() && (p == 0 || nodes_[0].rep->phase(p) == rep::PeerPhase::InWorld);
    }
    bool connected(rep::PeerId p) const { return nodes_[p].rep != nullptr; }
    bool knows(rep::PeerId me, rep::EntityId name) const override {
        const auto real = real_.find(name);
        return nodes_[me].rep && real != real_.end() && nodes_[me].rep->find(real->second) != nullptr;
    }
    u64 resyncs() const {
        u64 n = 0;
        for (const Node& node : nodes_)
            if (node.rep) n += node.rep->stats().resyncs;
        return n;
    }

    bool send(rep::PeerId from, rep::EntityId about, rep::EventKind kind, Bytes bytes, rep::Audience to, rep::Delivery how) override {
        rep::EntityId real = rep::kNoEntity;
        if (about != rep::kNoEntity) {
            const auto r = real_.find(about);
            if (r == real_.end()) return false;
            real = r->second;
        }
        return nodes_[from].rep && nodes_[from].rep->send_event(real, kind, bytes, to, how);
    }

    void add(rep::EntityId name, rep::Kind kind) override {
        const rep::EntityId id = nodes_[0].rep->spawn(kind, {});
        real_[name] = id;
        names_[id] = name;
    }
    void remove(rep::EntityId name) override {
        const auto r = real_.find(name);
        if (r == real_.end()) return;
        nodes_[0].rep->despawn(r->second);
        real_.erase(r);
    }

    /// The host goes to another scene. The things have to be added again.
    void open_world() {
        nodes_[0].rep->open_world({});
        real_.clear();
        nodes_[0].rep->world_ready(nodes_[0].rep->world());
        settle_in(nodes_[0]);
    }
    void join(rep::PeerId p) {
        Node& n = nodes_[p];
        n.owner = this;
        n.id = p;
        n.link = p == 0 ? net_.host() : net_.join(p);
        n.rep = rep::Replicator::create(*n.link, n, kBattleRules);
    }
    void leave(rep::PeerId p) {
        net_.lose(p, 0.05);
        nodes_[p].rep.reset();
        nodes_[p].link.reset();
    }
    void outage(rep::PeerId p, double seconds) { net_.outage(p, seconds); }

    void begin_frame(double dt) override {
        net_.now += dt;
        for (int i = 0; i < machines_; i++) {
            Node& n = nodes_[size_t(i)];
            if (!n.rep) continue;
            n.rep->receive(now());
            if (n.ready_at <= now()) {
                n.ready_at = 1e9;
                n.rep->world_ready(n.rep->world());
            }
            if (n.rep->in_world() && n.body == rep::kNoEntity) settle_in(n);
        }
    }
    void end_frame() override {
        for (int i = 0; i < machines_; i++) {
            Node& n = nodes_[size_t(i)];
            if (!n.rep) continue;
            if (n.body != rep::kNoEntity && n.rep->network_tick()) {
                const u32 step = n.steps++;
                n.rep->set_stream(n.body, game::player_stream::kBody, {reinterpret_cast<const u8*>(&step), 4}, n.rep->host_time());
            }
            n.rep->flush(now());
        }
    }

private:
    struct Node final : rep::Listener {
        RegistryNet* owner = nullptr;
        rep::PeerId id = 0;
        std::unique_ptr<rep::MemoryLink> link;
        std::unique_ptr<rep::Replicator> rep;
        rep::EntityId body = rep::kNoEntity;
        double ready_at = 1e9;
        u32 steps = 0;

        void world_opened() override {
            body = rep::kNoEntity;
            if (id != 0) ready_at = owner->now() + owner->random_.between(0.1, 1.5);  // his scene loads
            owner->on_world(id);
        }
        void event(rep::Entity* about, rep::EventKind kind, Bytes b, rep::PeerId from, double time) override {
            const auto name = about ? owner->names_.find(about->id) : owner->names_.end();
            owner->on_event(id, name == owner->names_.end() ? rep::kNoEntity : name->second, kind, b, from, time);
        }
        void peer_left(rep::PeerId p) override { owner->on_left(id, p); }
    };

    void settle_in(Node& n) {
        n.body = n.rep->spawn(game::kPlayer, {});
        const rep::EntityId gun = n.rep->spawn(game::kItem, {});
        real_[kGunOf + n.id] = gun;
        names_[gun] = kGunOf + n.id;
    }

    int machines_;
    net::Random random_;
    rep::MemoryNet net_;
    std::array<Node, rep::kMaxPeers> nodes_;
    std::map<rep::EntityId, rep::EntityId> real_, names_;
};

}  // namespace coop::combat
