// Whatever comes in, in whatever order, and however often the game throws: nothing sounds for ever, no voice is lost and
// none is touched after it was forgotten (script_port.hpp watches over that).
#include "net/random.hpp"
#include "script_port.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

constexpr rep::EntityId kThings = 40;  // their entities are 1 to 40

/// Of a game in which no sound ever ends by itself.
struct Storm : Desk {
    net::Random r;
    std::vector<Voice> mine;

    explicit Storm(u64 seed) : Desk(rep::PeerId(seed % 2)), r(seed) {
        for (rep::EntityId e = 1; e <= kThings; e++) port.owners[e] = rep::PeerId(r.below(4));
        for (Object o = 1; o <= kThings; o++) port.objects[o] = thing(o % 7 == 0 ? Source::Is::Enemy : Source::Is::Item, rep::EntityId(o), true);
    }

    Sound any_sound() {
        Sound s = sound(r.below(kMadeUpSounds + 1), {float(r.between(-70, 70)), 0, float(r.between(-70, 70))});
        if (r.chance(0.8)) s.from = rep::EntityId(1 + r.below(int(kThings) + 3));
        s.clash = r.chance(0.2);
        if (r.chance(0.3)) s.dials.set(Dial(r.below(kDials)), float(r.unit()));
        return s;
    }
    void one_thing() {
        const auto peer = [&] { return rep::PeerId(r.below(4)); };
        const double time = port.time + r.between(-1.5, 0.3);
        switch (r.below(16)) {
            case 0: case 1: case 2: {
                std::vector<Sound> some(size_t(1 + r.below(6)));
                for (Sound& s : some) s = any_sound();
                tells(peer(), some, time);
                break;
            }
            case 3: case 4: case 5: tells(peer(), goes(u32(r.below(12)), any_sound()), time); break;
            case 6: {
                News n{u32(r.below(12)), News::What::Turned, {}};
                n.sound.dials.set(Dial(r.below(kDials)), 1);
                tells(peer(), n, time);
                break;
            }
            case 7: tells(peer(), ends(u32(r.below(12)), r.chance(0.5)), time); break;
            case 8: {
                u8 rubbish[24];
                for (u8& b : rubbish) b = u8(r.below(256));
                core.event(r.chance(0.5) ? game::kSound : game::kLongSound, Bytes(rubbish).first(size_t(r.below(24))), peer(), time);
                break;
            }
            case 9: {
                const rep::EntityId e = rep::EntityId(1 + r.below(int(kThings)));
                if (r.chance(0.3)) port.owners.erase(e);
                else port.owners[e] = peer();
                if (r.chance(0.5)) port.shown[e] = {float(r.below(9)), 0, 0};
                else port.shown.erase(e);
                break;
            }
            case 10: core.peer_silent(peer(), r.chance(0.5)); break;
            case 11: if (r.chance(0.3)) core.peer_left(peer()); break;
            case 12: case 13: {
                const Voice v = make(any_sound(), Object(r.below(int(kThings) + 2)));
                if (v != 0) mine.push_back(v);
                break;
            }
            case 14:
                if (!mine.empty()) {
                    const Voice v = mine[size_t(r.below(int(mine.size())))];
                    if (r.chance(0.5)) game_stops(v);
                    else core.turned(v, Dial::Pitch, float(r.unit()));
                }
                break;
            default: port.throws += r.chance(0.3); break;
        }
    }
    /// Of the others, still to be heard here.
    int sounding() const {
        int n = 0;
        for (const auto& [v, p] : port.voices) n += p.speaker != kNative && !p.stopped && !p.over;
        return n;
    }
    static constexpr int kNative = -2;
};

}  // namespace

TEST(Chaos_NothingSoundsForEver) {
    int voices = 0, failures = 0;
    for (u64 seed = 1; seed <= 60; seed++) {
        Storm s(seed);
        for (int frame = 0; frame < 72 * 20; frame++) {
            for (int k = s.r.below(3); k > 0; k--) s.one_thing();
            s.frame();
            for (Voice v : s.mine) s.port.voice(v).speaker = Storm::kNative;
        }
        s.port.throws = 0;
        // Nobody says anything any more.
        s.run(std::max({kNoWord, kLongestShort, kRingsOn}) + 1);
        CHECK_MSG(s.sounding() == 0, "seed %d: %d still sound", int(seed), s.sounding());
        for (const auto& [v, p] : s.port.voices)
            if (p.speaker != Storm::kNative) CHECK_MSG(p.forgotten, "seed %d: voice %u was never forgotten", int(seed), v);
        // And all speakers are there again.
        const Vec3 at{1, 0, 0};
        s.port.shown[1] = at;
        std::vector<Sound> many(kMostSounds, Desk::sound(kBolt, at));
        for (Sound& x : many) x.from = 1;
        s.port.behind[2] = 0.1;
        s.tells(2, many, s.port.time);
        s.run(0.25);
        CHECK_EQ(s.port.sounding().size() >= size_t(kSpeakers), true);
        std::array<int, kSpeakers> used{};
        for (const auto& [v, p] : s.port.voices)
            if (p.speaker >= 0 && !p.stopped && !p.over) used[size_t(p.speaker)]++;
        for (int u : used) CHECK_EQ(u, 1);
        voices += int(s.port.voices.size());
        failures += s.failures;
        if (testing::failures() > 0) return;
    }
    CHECK(failures > 60);
    std::printf("    %d voices, %d failures of the game\n", voices, failures);
}
