#include "game/world/stock.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::world {

namespace {

constexpr float kInReach = 4;  // metres from my head. The game's terminal does nothing for who is further away than two
constexpr u32 kSeldom = 16;    // frames between two looks at a terminal that is out of my reach

/// Two who spend the last of it in the same moment both have what they have bought. Then it is empty, not below.
i32 kept(i64 sum, i32 most) {
    if (COOP_MUT("the_stock_has_no_ends")) return i32(sum);
    return i32(std::clamp(sum, i64(0), i64(std::max(most, 0))));
}
Units together(const Units& a, const Units& by, const Units& most) {
    return {kept(i64(a.meat) + by.meat, most.meat), kept(i64(a.metal) + by.metal, most.metal), kept(i64(a.mustard) + by.mustard, most.mustard)};
}
Units difference(const Units& from, const Units& to) { return {to.meat - from.meat, to.metal - from.metal, to.mustard - from.mustard}; }

rep::FieldId field_of(Key key) { return key ? value_field(0) : rep::FieldId(game::run_state::kStock); }

}  // namespace

// ---- the registry

void Stocks::begin(rep::Replicator& registry, bool host) {
    leave();
    registry_ = &registry;
    host_ = host;
}

void Stocks::add(int machine, Key key, Vec3 at, rep::EntityId says) {
    for (Store& s : stores_)
        if (s.key == key) {
            s.says = says;
            s.news = true;
            return;
        }
    Store s{.machine = machine, .key = key, .at = at, .says = says, .sum = {}, .counted = {}, .seen = {}, .acts = {}};
    if (!port_.stock(machine, s.seen)) return;
    if (host_) s.sum = s.seen.units;  // also what he has gathered while he was alone
    s.led = host_;
    stores_.push_back(std::move(s));
}

void Stocks::leave() {
    stores_.clear();
    registry_ = nullptr;
}

void Stocks::used(Bytes bytes, rep::PeerId who) {
    StockUse use;
    if (!host_ || who >= rep::kMaxPeers) return;
    if (!read(bytes, use)) {
        COOP_WARN("world: what player %d says about a stock cannot be read", int(who));
        return;
    }
    for (Store& s : stores_) {
        if (s.key != use.key || (use.number <= s.counted[who] && !COOP_MUT("acts_count_whenever_they_are_said"))) continue;
        s.counted[who] = use.number;
        s.sum = together(s.sum, use.by, s.seen.most);
        s.news = true;
    }
}

void Stocks::changed(const rep::Entity& e) {
    for (Store& s : stores_) s.news |= s.says == e.id && !host_;
}

void Stocks::repaired() {
    for (Store& s : stores_) {
        s.news = true;
        for (Act& a : s.acts) a.sent = COOP_MUT("acts_are_lost_in_a_repair");
    }
}

// ---- frame

/// Nobody but my player takes anything out here, and he only where he stands. A level has a dozen terminals.
bool Stocks::due(const Store& s, Vec3 head) const {
    return !s.key || s.news || distance_sq(s.at, head) < kInReach * kInReach || (frame_ + u32(s.machine)) % kSeldom == 0 || COOP_MUT("looks_where_nobody_stands");
}

void Stocks::update(Vec3 head) {
    if (!registry_) return;
    frame_++;
    for (Store& s : stores_) {
        s.watched = due(s, head);
        if (!s.watched) continue;
        look(s);
        if (!host_ && std::exchange(s.news, false)) hear(s);
        show(s);
    }
    pass_on();
}

void Stocks::late() {
    if (!registry_) return;
    for (Store& s : stores_)
        if (s.watched) look(s);
    pass_on();
}

/// What the game has changed since the last look is my player's doing.
void Stocks::look(Store& s) {
    StockPort::Stock now;
    s.there = port_.stock(s.machine, now);
    if (!s.there) return;
    const StockPort::Stock before = std::exchange(s.seen, now);
    if (now.begun != before.begun && !COOP_MUT("a_new_level_uses_everything_up")) {
        if (!host_) return;  // show() puts it right
        s.sum = now.units;
        s.news = true;
        return;
    }
    const Units by = difference(before.units, now.units);
    if (by == Units{}) return;
    if (host_) {
        s.sum = together(s.sum, by, now.most);
        s.news = true;
    } else if (s.led) {
        s.acts.push_back({++number_, by});
    }
}

void Stocks::hear(Store& s) {
    const rep::Entity* e = registry_->find(s.says);
    const Bytes said = e ? e->state(field_of(s.key)) : Bytes{};
    StockState state;
    const bool led = read(said, state);
    if (!led && !said.empty()) COOP_WARN("world: what the host says about a stock cannot be read");
    if (!led) {
        // Without him it is my player's own, as he sees it now.
        s.led = false;
        s.acts.clear();
        return;
    }
    const u32 counted = state.counted[registry_->self()];
    // Somebody else can have had my place before me.
    if (!std::exchange(s.led, true) && !COOP_MUT("newcomers_count_from_one")) number_ = std::max(number_, counted);
    s.sum = state.units;
    std::erase_if(s.acts, [&](const Act& a) { return a.number <= counted; });
}

void Stocks::show(Store& s) {
    if (!s.there || !s.led) return;
    Units all = s.sum;
    if (!COOP_MUT("my_own_acts_jump_back"))
        for (const Act& a : s.acts) all = together(all, a.by, s.seen.most);
    if (all == s.seen.units) return;
    const game::Applying others;
    port_.set_stock(s.machine, all);
    s.there = port_.stock(s.machine, s.seen);
}

void Stocks::pass_on() {
    for (Store& s : stores_) {
        if (host_) {
            if (s.news) s.news = !registry_->set_state(s.says, field_of(s.key), Small(StockState{s.sum, s.counted}));
            continue;
        }
        for (Act& a : s.acts)
            if (!a.sent) a.sent = registry_->send_event(rep::kNoEntity, game::kStockUse, Small(StockUse{s.key, a.number, a.by}), rep::Audience::host(), rep::Delivery::Ordered);
    }
}

// ---- what is

bool Stocks::at_rest() const {
    return std::all_of(stores_.begin(), stores_.end(), [&](const Store& s) { return !s.news && s.acts.empty() && (!s.led || !s.there || s.seen.units == s.sum); });
}

const Units* Stocks::vending() const {
    for (const Store& s : stores_)
        if (!s.key && s.led) return &s.seen.units;
    return nullptr;
}

}  // namespace coop::world
