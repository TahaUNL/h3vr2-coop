// How often everybody has died in the level that stands, what follows from it, and what it costs. The table is here and nowhere else: how long one
// waits, when one is out until the next level, the price (docs/SCENES.md, 4). Without the game.
#pragma once

#include <array>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "base/bytes.hpp"
#include "game/run/few.hpp"
#include "game/run/run.hpp"
#include "rep/types.hpp"

namespace coop::run {

/// Outside of levels it is always this, and nobody counts.
inline constexpr double kRespawn = 10;  // seconds
inline constexpr double kNever = std::numeric_limits<double>::infinity();

/// Seconds after the first death of a level, the second … Who dies once more is out until the next one.
std::span<const double> waits(Respawns);
/// After death number `death` of a level. 0: of none.
double wait_after(Respawns, int death);
/// For how long somebody is out, in words. `last`: no level comes after this one.
constexpr std::string_view until(bool last) { return last ? "until the run ends" : "until the next level"; }
/// So often somebody comes back.
inline int lives(Respawns respawns) { return int(waits(respawns).size()); }
/// Death number n costs n times what the game's own score takes for one. All of them together, in such pieces.
int price_of(int deaths);

/// Which deaths of a level one score pays for: those after the first `before`, up to `deaths`. Whoever comes back into a level and does not go on with the
/// score that he had there begins a new one; the deaths of before were paid for with the old one, or have gone with it.
struct Bill {
    int before = 0, deaths = 0;
    int often() const { return deaths - before; }
    /// In the same pieces.
    int price() const { return price_of(deaths) - price_of(before); }
    friend bool operator==(const Bill&, const Bill&) = default;
};

/// One player in the level that stands.
struct Fate {
    rep::PeerId peer = rep::kNoPeer;
    u8 deaths = 0;
    /// Of so many deaths he need not wait any more: the last one who was up has gone, and everybody has got up.
    u8 spared = 0;
    /// He is up again, or on his way.
    bool is_spared() const { return deaths > 0 && deaths <= spared; }
    bool out(Respawns respawns) const { return deaths > lives(respawns) && !is_spared(); }
    friend bool operator==(const Fate&, const Fate&) = default;
};

/// What the host tells of it. Only of those who are there, and who have died.
struct Fates {
    u8 visit = 0;  // the level: another number is another one
    Few<Fate, size_t(rep::kMaxPeers)> all;
    /// Nothing is known of him: he has not died.
    Fate of(rep::PeerId) const;
    friend bool operator==(const Fates&, const Fates&) = default;
};
/// Appends to `out`.
void encode(const Fates&, std::vector<u8>& out);
std::optional<Fates> decode_fates(Bytes);

/// Of the host. It belongs to a level and not to a session: whoever leaves and comes back goes on where he was, by the number of his headset.
class Book {
public:
    /// The level that stands. Another one: from nothing. `visit`: of its scene, on the host's machine.
    void level(u64 run, u32 visit);
    /// Who that is now. `who`: his headset for good (mod::session::lasting_id). 0: nobody knows, and he is a stranger the next time.
    void here(rep::PeerId, u64 who);
    void left(rep::PeerId);
    /// He says that it was so many. The largest number counts, so it can be told twice, or late.
    void died(rep::PeerId, int deaths);
    /// Everybody gets up, also who is away: nobody is out any more. His next death counts on.
    void spare_all();

    Fate of(rep::PeerId) const;
    Fates fates() const;

private:
    struct Line {
        u64 who = 0;
        Fate fate;  // its peer: kNoPeer while he is away
    };
    Line* find(rep::PeerId);

    u64 run_ = 0;
    u32 visit_ = 0;
    std::vector<Line> lines_;
};

}  // namespace coop::run
