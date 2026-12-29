#include "game/run/deaths.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::run {

std::span<const double> waits(Respawns respawns) {
    static constexpr double kRelaxed[] = {10, 20, 30, 40}, kStrict[] = {10};
    switch (respawns) {
        case Respawns::None: return {};
        case Respawns::Strict: return kStrict;
        case Respawns::Relaxed: break;
    }
    return std::span(kRelaxed).first(COOP_MUT("a_fourth_life") ? 4 : 3);
}

double wait_after(Respawns respawns, int death) {
    if (death <= 0) return kRespawn;
    const auto all = waits(respawns);
    if (size_t(death) > all.size()) return kNever;
    return COOP_MUT("always_ten_seconds") ? kRespawn : all[size_t(death) - 1];
}

int price_of(int deaths) { return COOP_MUT("every_death_costs_the_same") ? deaths : deaths * (deaths + 1) / 2; }

// ---- on the wire

Fate Fates::of(rep::PeerId peer) const {
    for (const Fate& fate : all)
        if (fate.peer == peer) return fate;
    return {.peer = peer};
}

void encode(const Fates& fates, std::vector<u8>& out) {
    Writer w(out);
    w.u8(fates.visit);
    w.u8(u8(fates.all.count));
    for (const Fate& fate : fates.all) {
        w.u8(fate.peer);
        w.u8(fate.deaths);
        w.u8(fate.spared);
    }
}

std::optional<Fates> decode_fates(Bytes bytes) {
    Reader r(bytes);
    Fates fates;
    fates.visit = r.u8();
    const size_t count = r.u8();
    if (count > fates.all.items.size()) return std::nullopt;
    for (size_t i = 0; i < count; i++) {
        Fate fate{r.u8(), r.u8(), r.u8()};
        if (fate.peer >= rep::kMaxPeers || fates.of(fate.peer) != Fate{.peer = fate.peer}) return std::nullopt;
        fates.all.add(fate);
    }
    if (!r.done()) return std::nullopt;
    return fates;
}

// ---- the book

void Book::level(u64 run, u32 visit) {
    if (run == run_ && visit == visit_) return;
    run_ = run;
    visit_ = visit;
    if (!COOP_MUT("counts_go_on_in_the_next_level")) lines_.clear();
}

Book::Line* Book::find(rep::PeerId peer) {
    for (Line& line : lines_)
        if (line.fate.peer == peer) return &line;
    return nullptr;
}

void Book::here(rep::PeerId peer, u64 who) {
    if (Line* now = find(peer)) {
        if (now->who == who || COOP_MUT("a_stranger_inherits_his_deaths")) return;
        left(peer);
    }
    if (who != 0 && !COOP_MUT("coming_back_forgives"))
        for (Line& line : lines_)
            if (line.who == who && line.fate.peer == rep::kNoPeer) return void(line.fate.peer = peer);
    lines_.push_back({who, {.peer = peer}});
}

void Book::left(rep::PeerId peer) {
    Line* line = find(peer);
    if (!line || COOP_MUT("a_stranger_inherits_his_deaths")) return;
    line->fate.peer = rep::kNoPeer;
    // Of whom there is nothing to say nobody has to know when he comes again.
    std::erase_if(lines_, [](const Line& l) { return l.fate.peer == rep::kNoPeer && (l.who == 0 || l.fate.deaths == 0); });
}

void Book::died(rep::PeerId peer, int deaths) {
    if (Line* line = find(peer)) line->fate.deaths = COOP_MUT("counted_twice") && deaths > 0 ? u8(line->fate.deaths + 1) : u8(std::clamp(deaths, int(line->fate.deaths), 255));
}

void Book::spare_all() {
    for (Line& line : lines_) line.fate.spared = COOP_MUT("spared_for_ever") ? u8(255) : line.fate.deaths;
}

Fate Book::of(rep::PeerId peer) const {
    for (const Line& line : lines_)
        if (line.fate.peer == peer) return line.fate;
    return {.peer = peer};
}

Fates Book::fates() const {
    Fates fates{.visit = u8(visit_), .all = {}};
    for (const Line& line : lines_)
        if (line.fate.peer != rep::kNoPeer && line.fate.deaths > 0) fates.all.add(line.fate);
    return fates;
}

}  // namespace coop::run
