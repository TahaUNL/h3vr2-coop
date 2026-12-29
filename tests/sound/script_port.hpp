// One machine whose game does what the test says, and writes down what is asked of it.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "game/schema.hpp"
#include "game/sound/core.hpp"
#include "made_up_table.hpp"
#include "testing.hpp"

namespace coop::sound {

inline constexpr double kFrame = 1.0 / 72;

class ScriptPort final : public Port {
public:
    // ---- what the test says
    rep::PeerId me = 0;
    double time = 100;                       // of the session
    std::map<rep::PeerId, double> behind;    // seconds that he is shown behind it; not there: nothing heard of him yet
    std::array<bool, rep::kMaxPeers> here{true, true, true, true};
    std::map<rep::EntityId, rep::PeerId> owners;
    std::set<rep::EntityId> players;
    std::map<Object, Source> objects;
    std::map<rep::EntityId, Vec3> shown;
    std::set<rep::EntityId> unseen_goods;  // of a merchant whom my player has not found
    u8 shut = 0;                           // the store of one
    std::map<rep::EntityId, Person> people;  // whom one can talk to, if there is anything to be said about him
    std::map<rep::EntityId, Quat> turned_by;  // not there: not at all
    Nearby nearby;
    std::map<rep::PeerId, Vec3> heads{{rep::PeerId(0), Vec3{}}};
    std::vector<int> unknown;                // events that this build does not have
    bool mute = false;                       // the game does not play anything
    int throws = 0;                          // so many calls into the game fail
    int broken = -1;                         // the game throws whenever it is to play this
    std::vector<std::pair<Made, Voice>> going;  // on, before anybody listens

    // ---- what was asked
    struct Sent {
        rep::EventKind kind;
        std::vector<u8> bytes;
        rep::Audience to;
        rep::Delivery how;
    };
    std::vector<Sent> sent;
    struct Played {
        Sound sound;
        int speaker;
        Vec3 at;
        Quat looks{};
        bool stopped = false, over = false, stranded = false, forgotten = false;
        std::map<Dial, float> turned;
    };
    std::map<Voice, Played> voices;
    Voice last = 0;
    std::vector<rep::EntityId> hushed;
    int asked_known = 0, music = 0, cries = 0;
    bool speechless = false;                 // this build has no voice for a cry

    /// The game plays something by itself; the voice is what its caller gets.
    Voice native() {
        voices[++last] = {};
        return last;
    }
    Played& voice(Voice v) { return voices.at(v); }
    std::vector<Voice> sounding() const {
        std::vector<Voice> all;
        for (const auto& [v, p] : voices)
            if (!p.stopped && !p.over) all.push_back(v);
        return all;
    }
    std::vector<Sound> sounds_sent() const {
        std::vector<Sound> all, some;
        for (const Sent& s : sent)
            if (s.kind == game::kSound) {
                CHECK(decode(made_up_table(), s.bytes, some));
                CHECK(s.how == rep::Delivery::Loose);
                all.insert(all.end(), some.begin(), some.end());
            }
        return all;
    }
    std::vector<News> news_sent(int to = -1) const {
        std::vector<News> all, some;
        for (const Sent& s : sent)
            if (s.kind == game::kLongSound && (to < 0 ? s.to.to == rep::Audience::To::Others : s.to.peer == to)) {
                CHECK(decode(made_up_table(), s.bytes, some));
                CHECK(s.how == rep::Delivery::Ordered);
                all.insert(all.end(), some.begin(), some.end());
            }
        return all;
    }

    // ---- Port
    rep::PeerId self() const override { return me; }
    double host_time() const override { return time; }
    double playback(rep::PeerId p) const override {
        const auto b = behind.find(p);
        return b != behind.end() ? time - b->second : 0;
    }
    bool in_world(rep::PeerId p) const override { return here[p]; }
    rep::PeerId owner(rep::EntityId e) const override {
        const auto o = owners.find(e);
        return o != owners.end() ? o->second : rep::kNoPeer;
    }
    bool is_player(rep::EntityId e) const override { return players.contains(e); }
    bool send(rep::EventKind kind, Bytes b, rep::Audience to, rep::Delivery how) override {
        sent.push_back({kind, {b.begin(), b.end()}, to, how});
        return here[me];
    }
    Source what_is(Object o) override {
        looked++;
        const auto s = objects.find(o);
        return s != objects.end() ? s->second : Source{};
    }
    Nearby around(Vec3, float) override { return nearby; }
    bool ears(rep::PeerId p, Vec3& out) override {
        const auto h = heads.find(p);
        if (h == heads.end()) return false;
        out = h->second;
        return true;
    }
    bool where(rep::EntityId e, int, Pose& out) override {
        const auto s = shown.find(e);
        if (s == shown.end()) return false;
        const auto t = turned_by.find(e);
        out = {s->second, t != turned_by.end() ? t->second : Quat{}};
        return true;
    }
    Person person(rep::EntityId e) override {
        const auto he = people.find(e);
        return he == people.end() ? Person::Nobody : he->second;
    }
    bool of_a_shut_store(const Sound& s) override { return s.from != rep::kNoEntity ? unseen_goods.contains(s.from) : s.store != 0 && s.store == shut; }
    bool known(const Event& e) override {
        asked_known++;
        fail_perhaps();
        for (int u : unknown)
            if (made_up(u) == e) return false;
        return true;
    }
    Voice play(const Sound& s, int speaker, const Pose& at) override {
        if (broken >= 0 && s.event == made_up(broken)) throw std::runtime_error("this one is broken");
        fail_perhaps();
        if (mute) return 0;
        voices[++last] = {s, speaker, at.p, at.q};
        return last;
    }
    bool cry(bool dying, Sound& out) override {
        fail_perhaps();
        if (speechless) return false;
        out.event = made_up(kVoice);
        out.line = (dying ? "dies_" : "ow_") + std::to_string(++cries);
        out.urgent = dying;
        return true;
    }
    void put(int speaker, const Pose& at) override {
        for (auto& [v, p] : voices)
            if (p.speaker == speaker && !p.stopped && !p.over) p.at = at.p, p.looks = at.q;
    }
    Life life(Voice v) override {
        const Played& p = voices.at(v);
        CHECK_MSG(!p.forgotten, "voice %u is asked about after it was forgotten", v);
        return p.stopped || p.over ? Life::Over : p.stranded ? Life::Stranded : Life::Sounds;
    }
    void turn(Voice v, Dial d, float value) override {
        fail_perhaps();
        voices.at(v).turned[d] = value;
    }
    void stop(Voice v) override {
        CHECK_MSG(!voices.at(v).forgotten, "voice %u is stopped after it was forgotten", v);
        voices.at(v).stopped = true;
        if (on_stop) on_stop(v);
        fail_perhaps();
    }
    void forget(Voice v) override {
        CHECK_MSG(!voices.at(v).forgotten, "voice %u is forgotten twice", v);
        voices.at(v).forgotten = true;
    }
    void running(const Table&, std::vector<std::pair<Made, Voice>>& out) override {
        out.insert(out.end(), going.begin(), going.end());
        going.clear();
    }
    void raise_music() override { music++; }
    void hush(rep::EntityId e) override {
        hushed.push_back(e);
        people[e] = Person::Nobody;
    }

    int looked = 0;
    std::function<void(Voice)> on_stop;  // the hook on PlayingSound.Stop sees this call too

private:
    void fail_perhaps() {
        if (throws <= 0) return;
        throws--;
        throw std::runtime_error("the game has thrown");
    }
};

/// The machine with its core. Everything that the game does goes through the same steps as in the hooks.
struct Desk {
    ScriptPort port;
    Core core{made_up_table(), port};
    double now = 1000;  // this machine's own clock

    explicit Desk(rep::PeerId me = 0) {
        port.me = me;
        port.heads = {{me, Vec3{}}};
        port.on_stop = [this](Voice v) { core.stopped(v); };
        core.session_started();
        for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
            if (p != me) port.behind[p] = 0.1;
        frame();
        port.sent.clear();
    }

    void update() {
        try {
            core.update(now);
        } catch (const std::runtime_error&) {
            failures++;
        }
    }
    void late(bool tick = true) {
        try {
            core.late(now, tick);
        } catch (const std::runtime_error&) {
            failures++;
        }
    }
    void frame() {
        now += kFrame;
        port.time += kFrame;
        update();
        late();
    }
    void run(double seconds) {
        for (double t = 0; t < seconds; t += kFrame) frame();
    }

    static Sound sound(int event, Vec3 at = {}) {
        Sound s;
        s.event = made_up(event);
        s.at = at;
        return s;
    }
    /// The game calls Audio.PlaySound. 0: it was swallowed.
    Voice make(int event, Object object = 0, Vec3 at = {}) { return make(sound(event, at), object); }
    Voice make(const Sound& s, Object object = 0) {
        const Answer a = core.asks({object, s});
        if (!a.play) return 0;
        const Voice v = port.native();
        port.voice(v).sound = s;
        if (a.follow != 0) {
            port.voice(v).forgotten = false;
            core.follows(a.follow, v);
        } else {
            port.voice(v).forgotten = true;  // the glue has never kept it
        }
        return v;
    }
    /// The game's code ends a sound that it has kept.
    void game_stops(Voice v) {
        port.voice(v).stopped = true;
        core.stopped(v);
    }

    /// Another machine tells something.
    void tells(rep::PeerId from, const std::vector<Sound>& sounds, double time) {
        std::vector<u8> b;
        encode(made_up_table(), sounds, b);
        core.event(game::kSound, b, from, time);
    }
    void tells(rep::PeerId from, const News& news, double time) {
        std::vector<u8> b;
        encode(made_up_table(), std::span<const News>(&news, 1), b);
        core.event(game::kLongSound, b, from, time);
    }
    static News goes(u32 number, const Sound& s) { return {number, News::What::Goes, s}; }
    static News ends(u32 number, bool cut) { return {number, cut ? News::What::Cut : News::What::Over, {}}; }

    int failures = 0;
};

inline Source thing(Source::Is is, rep::EntityId entity, bool mine = true, int part = 0) {
    Source s;
    s.is = is;
    s.entity = entity;
    s.mine = mine;
    s.part = part;
    return s;
}

}  // namespace coop::sound
