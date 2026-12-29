// A registry without network and a feature that writes down what it is told.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "mod/module.hpp"
#include "rep/replicator.hpp"
#include "testing.hpp"

namespace coop::mod {

struct FakeEntity final : rep::Entity {
    FakeEntity(rep::EntityId of_id, rep::Kind of_kind) { id = of_id, kind = of_kind; }
};

struct FakeRegistry final : rep::Replicator {
    std::map<rep::EntityId, FakeEntity*> entities;
    bool readable = true;
    rep::PeerPhase my_phase = rep::PeerPhase::InWorld;
    rep::PeerId me = 1;
    std::set<rep::PeerId> others;  // in the same world
    std::vector<std::pair<rep::EventKind, std::vector<u8>>> events;  // that this machine has sent

    void receive(double) override {}
    void flush(double) override {}
    double host_time() const override { return 0; }
    bool network_tick() const override { return true; }
    rep::Playback playback(rep::PeerId) const override { return {}; }
    rep::WorldId open_world(Bytes) override { return 1; }
    bool world_ready(rep::WorldId) override { return true; }
    bool in_world() const override { return readable; }
    rep::WorldId world() const override { return 1; }
    Bytes world_description() const override { return {}; }
    rep::PeerId self() const override { return me; }
    rep::PeerPhase phase(rep::PeerId p) const override { return p == me || others.count(p) ? my_phase : rep::PeerPhase::Absent; }
    bool silent(rep::PeerId) const override { return false; }
    rep::Entity* find(rep::EntityId id) const override {
        const auto at = entities.find(id);
        return at == entities.end() ? nullptr : at->second;
    }
    rep::EntityId spawn(rep::Kind, Bytes, std::span<const rep::FieldValue>, std::span<const rep::FieldValue>) override { return 0; }
    bool despawn(rep::EntityId) override { return false; }
    bool set_state(rep::EntityId, std::span<const rep::FieldValue>) override { return false; }
    bool set_stream(rep::EntityId, rep::FieldId, Bytes, double) override { return false; }
    bool claim(std::span<const rep::EntityId>, Bytes) override { return false; }
    bool give(std::span<const rep::EntityId>, rep::PeerId, Bytes) override { return false; }
    bool send_event(rep::EntityId, rep::EventKind kind, Bytes b, rep::Audience, rep::Delivery) override {
        events.push_back({kind, {b.begin(), b.end()}});
        return true;
    }
    rep::Stats stats() const override { return {}; }

private:
    void visit(rep::Kind, void (*)(void*, rep::Entity&), void*) override {}
};

/// Writes "name.call" for everything it is told into a common list, and throws where it is asked to.
class Recorder : public Module {
public:
    static inline std::vector<std::string> told;
    static std::string all() {
        std::string out;
        for (const std::string& s : told) out += (out.empty() ? "" : " ") + s;
        told.clear();
        return out;
    }

    using Module::Module;
    std::string bad;       // the call that throws
    double takes = 0;      // seconds of the test clock for every call
    bool says_yes = true;  // approve()
    float weight = 1;
    Pose pose;
    bool shows = false;
    bool rests = true, rests_between = true;  // can_rest()
    int rests_for = 0, watches_for = 0;       // frames until there is nothing more to do

    void install() override { tell("install"); }
    void session_started() override { tell("session_started"); }
    void session_ended() override { tell("session_ended"); }
    void world_opened() override { tell("world_opened"); }
    void scene_ready() override { tell("scene_ready"); }
    void scene_leaving() override { tell("scene_leaving"); }
    bool can_rest(bool between) override { return between ? rests_between : rests; }
    bool rest() override {
        tell("rest");
        return --rests_for <= 0;
    }
    bool watch(const Frame&) override {
        tell("watch");
        return --watches_for <= 0;
    }
    void update(const Frame&) override { tell("update"); }
    void fixed(const Frame&) override { tell("fixed"); }
    void late(const Frame&) override { tell("late"); }
    void spawned(rep::Entity& e) override { tell("spawned", int(e.id)); }
    void despawned(rep::Entity& e) override { tell("despawned", int(e.id)); }
    void owner_changed(rep::Entity& e, rep::PeerId, Bytes) override { tell("owner_changed", int(e.id)); }
    void state_changed(rep::Entity&, rep::FieldId f) override { tell("state_changed", f); }
    void streamed(rep::Entity&, rep::FieldId f) override { tell("streamed", f); }
    void event(rep::Entity*, rep::EventKind k, Bytes, rep::PeerId, double) override { tell("event", k); }
    bool approve(rep::PeerId, std::span<rep::Entity* const> group, Bytes) override {
        tell("approve", int(group.size()));
        return says_yes;
    }
    void refused(std::span<rep::Entity* const> group, Bytes) override { tell("refused", int(group.size())); }
    void resynced() override { tell("resynced"); }
    void peer_joined(rep::PeerId p) override { tell("peer_joined", p); }
    void peer_left(rep::PeerId p) override { tell("peer_left", p); }
    void peer_silent(rep::PeerId p, bool) override { tell("peer_silent", p); }
    float priority(const rep::Entity&, rep::PeerId) override {
        tell("");
        return weight;
    }
    std::string counted = "things 3";
    void numbers(std::string& line) override { line += counted; }
    bool pose_of(const rep::Entity&, int, Pose& out) override {
        tell("");
        out = pose;
        return shows;
    }
    bool identify(::game::Collider*, Identity& out) override {
        tell("");
        out.part = 7;
        return shows;
    }

private:
    void tell(const char* what, int number = -1);
};

}  // namespace coop::mod
