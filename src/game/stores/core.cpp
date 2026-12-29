#include "game/stores/core.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "game/schema.hpp"

namespace coop::stores {

namespace {

constexpr rep::FieldId kField = game::run_state::kStores;
constexpr double kPause = 0.5;     // seconds, between the host's goods and his own: the old boxes have to be gone from the shelves
constexpr double kPatience = 3;    // seconds in a world whose host does not say a word about his stores: he has this feature off

rep::Entity* run_of(rep::Replicator& registry) {
    rep::Entity* run = nullptr;
    registry.each(game::kRun, [&](rep::Entity& e) { run = &e; });
    return run;
}

}  // namespace

const char* Core::name_of(Is is) {
    static const char* const names[] = {"unknown", "shut", "held back", "common", "empty", "being filled", "half filled", "his own"};
    return names[int(is)];
}

void Core::set(int n, Is now) {
    if (is_[n] == now) return;
    COOP_DEBUG("stores: %d was %s and is %s", n, name_of(is_[n]), name_of(now));
    is_[n] = now;
}

// ---- life

void Core::session_started(rep::Replicator& registry, bool host) {
    registry_ = &registry;
    host_ = host;
    bits_ = 0;
    decided_ = 0;
    told_ = false;
    news_ = true;
    in_since_ = -1;
}

void Core::session_ended(bool goes_on) {
    if (!registry_) return;
    if (goes_on && !host_) finish_what_is_begun();
    if (host_) {
        look_at_the_books();
        if (goes_on) take_back();
        bits_ = 0;
        list_again_ = COOP_MUT("the_list_ends_with_the_session") ? 0 : 2;
    } else {
        for (int n = 1; n <= count_; n++)
            if (is_[n] == Is::Common) {
                empty(n);
                if (goes_on) set(n, Is::Unknown);  // and stays so until his next hub
            }
    }
    registry_ = nullptr;
    host_ = false;
    for (auto& all : on_sale_) all.clear();
}

/// The old scene stands for a moment longer. What is sold in it from now on nobody hears of.
void Core::world_opened() {
    look_at_the_books();
    for (int n = 1; n <= count_; n++)
        if (common(n) && owed_[n] && whole_[n] && !port_.sells_to_nobody(n)) port_.save(n);
    bits_ = 0;
    decided_ = 0;
    told_ = false;
    news_ = true;
    in_since_ = -1;
    list_again_ = 0;
    for (auto& all : on_sale_) all.clear();
    std::fill(std::begin(owed_), std::end(owed_), false);
}

/// This feature stops, and he stands in the scene. No frame comes any more in which a store could be opened, or the rest of his own goods could come out: what he bought then would be written down with
/// what stands there, and the rest would be lost.
void Core::finish_what_is_begun() {
    if (COOP_MUT("the_rest_stays_away")) return;
    for (int n = 1; n <= count_; n++) {
        if (is_[n] == Is::Held) opened(n);
        if (is_[n] == Is::Empty || is_[n] == Is::Filling) fill_at_once(n);
    }
}

void Core::scene_leaving(bool stands) {
    if (stands) finish_what_is_begun();
    list_again_ = 0;
    version_ = 0;
    decided_ = 0;
    for (auto& all : on_sale_) all.clear();
    std::fill(std::begin(owed_), std::end(owed_), false);
    if (held_lately_) return;  // the stores of the next one have been there before anybody has said that the old one goes
    count_ = 0;
    for (int n = 0; n <= kMost; n++) is_[n] = Is::Unknown, by_us_[n] = mourned_[n] = unsaved_[n] = false;
}

void Core::state_changed(const rep::Entity& e) { news_ |= e.kind == game::kRun; }

// ---- asked by hooks

bool Core::hold_back(int n, bool guest) {
    if (!in(n)) return false;
    held_lately_ = true;
    by_us_[n] = mourned_[n] = unsaved_[n] = false;
    if (!guest || COOP_MUT("he_draws_goods_of_his_own")) {
        is_[n] = Is::Unknown;
        return false;
    }
    const bool found = port_.found(n) || COOP_MUT("the_host_opens_the_store_for_all");
    is_[n] = found ? Is::Held : Is::Shut;
    return found;
}

bool Core::may_save(int n) {
    if (!in(n) || is_[n] == Is::Own || is_[n] == Is::Unknown || COOP_MUT("the_loan_is_written_down")) return true;
    if (is_[n] == Is::Filling && COOP_MUT("half_a_shelf_is_written_down")) return true;
    // Later, when all of his own stand there. What he buys of the host's is none of them: of his own the game finds no place for one now and then, and that would be lost with it.
    if (is_[n] == Is::Filling || COOP_MUT("what_he_buys_counts_for_his_own")) unsaved_[n] = true;
    return false;
}

// ---- a frame

void Core::update(const Moment& m) {
    held_lately_ = false;
    count_ = std::min(port_.count(), kMost);
    if (count_ == 0) return;
    find_out(m);
    if (registry_ && host_) {
        decide(m);
    } else {
        if (registry_ && m.in_world && in_since_ < 0) in_since_ = m.now;
        if (registry_ && m.in_world && news_) read();
        for (int n = 1; n <= count_; n++)
            if (look(n, m) && !m.black) break;
    }
    // Nobody has told the game of the death of a merchant whom it has not called itself.
    for (int n = 1; n <= count_; n++) {
        if (!by_us_[n] || COOP_MUT("nobody_mourns_the_merchant")) continue;
        const Port::Death death = port_.death(n);
        // Who has died as the merchant of all stays that until he is gone, also in the moment in which his body is my player's own again.
        if (death == Port::Death::Own && !mourned_[n]) port_.mourn(n);
        mourned_[n] = death == Port::Death::Own || (death == Port::Death::Common && !COOP_MUT("the_dead_of_all_is_mourned_late"));
    }
    make_lists(m);
}

/// Stores that the game has opened, or has switched off, while nobody was asked.
void Core::find_out(const Moment& m) {
    if (!m.built) return;
    for (int n = 1; n <= count_; n++)
        if (is_[n] == Is::Unknown) set(n, !port_.stands_open(n) ? Is::Shut : registry_ && !host_ && port_.untouched(n) ? Is::Held : Is::Own);
}

// ---- the host

/// Once in each of his worlds, before anybody can enter it. From then on it is only taken back.
void Core::decide(const Moment& m) {
    if (bits_ && !m.items) return take_back();
    if (!m.built || m.here == 0 || decided_ == m.here || (m.in_world && !COOP_MUT("the_bit_comes_back"))) return;
    if (registry_->world() != m.here || !run_of(*registry_)) return;
    decided_ = m.here;
    bits_ = 0;
    for (int n = 1; n <= count_; n++) {
        // He was a guest a moment ago.
        if (is_[n] == Is::Held) opened(n);
        if (is_[n] == Is::Empty || is_[n] == Is::Filling) fill_at_once(n);
        if (m.items && is_[n] == Is::Own) bits_ |= u8(1 << (n - 1));
    }
    say();
    version_ = 0;
}

void Core::say() {
    rep::Entity* run = run_of(*registry_);
    if (!run || !registry_->set_state(run->id, kField, Bytes(&bits_, 1))) COOP_WARN("stores: nobody hears which stores are common (%x)", unsigned(bits_));
}

/// His goods are his alone again. The items hear it by common().
void Core::take_back() {
    if (!bits_) return;
    look_at_the_books();
    bits_ = 0;
    if (registry_->in_world()) say();
    for (auto& all : on_sale_) all.clear();
    list_again_ = 2;
}

// ---- a guest

void Core::read() {
    news_ = false;
    const rep::Entity* run = run_of(*registry_);
    const Bytes said = run ? run->state(kField) : Bytes{};
    told_ = said.size() == 1;
    bits_ = told_ ? said[0] : 0;
}

/// One store. True: something has happened that is enough for a frame.
bool Core::look(int n, const Moment& m) {
    const bool playing = registry_ && m.in_world;
    const bool said = playing && (told_ || m.now - in_since_ > kPatience);
    switch (is_[n]) {
        case Is::Held:
            if (registry_ ? !playing || (m.items && !said) : m.coming_back) return false;
            if (!playing || !m.items || !(bits_ >> (n - 1) & 1)) return opened(n), true;
            by_us_[n] = true;
            set(n, Is::Common);
            port_.call_merchant(n);
            // He has come home alive since they were written down, and the game has given them up without a word to the file.
            if (!port_.has_saved_goods(n) && !COOP_MUT("earned_goods_are_forgotten")) port_.save_has_changed();
            return true;
        case Is::Common:
            if (playing && (!m.items || (told_ && !(bits_ >> (n - 1) & 1)))) empty(n), since_[n] = m.now;
            return false;
        case Is::Empty:
            if (since_[n] < 0) since_[n] = m.now;
            if ((m.coming_back && !COOP_MUT("goods_come_while_he_is_coming_back")) || m.now - since_[n] < kPause || COOP_MUT("his_own_goods_stay_away")) return false;
            // He has killed him, and it was his own: then he has given up his goods as well.
            if (port_.found(n)) set(n, Is::Filling), step_[n] = 0;
            return false;
        default: return false;
    }
}

/// The game does what it was about to do.
void Core::opened(int n) {
    set(n, Is::Own);
    port_.start(n);
}

void Core::empty(int n) {
    if (!COOP_MUT("a_scan_outlives_its_store")) port_.stop_scanners(n);
    if (!COOP_MUT("the_shelves_are_still_full")) port_.forget_goods(n);
    set(n, Is::Empty);
    since_[n] = -1;
}

// ---- his own goods

bool Core::fills() const {
    return std::any_of(std::begin(is_), std::end(is_), [](Is is) { return is == Is::Filling; });
}

bool Core::at_rest() const {
    return list_again_ == 0 && std::none_of(is_ + 1, is_ + 1 + count_, [&](const Is& is) {
        return is == Is::Held || is == Is::Filling || (is == Is::Empty && port_.found(int(&is - is_)));
    });
}

bool Core::work() {
    for (int n = 1; n <= count_; n++) {
        if (is_[n] != Is::Filling) continue;
        const Port::Filled done = port_.fill(n, step_[n], false);
        if (done == Port::Filled::Working) return false;
        step_[n]++;
        if (done == Port::Filled::More) return false;
        set(n, done == Port::Filled::Done ? Is::Own : Is::Half);
        if (done == Port::Filled::Failed) COOP_WARN("stores: not all goods of store %d can be made. Those that are written down stay as they are", n);
        if (is_[n] == Is::Own && std::exchange(unsaved_[n], false)) port_.save(n);
        break;
    }
    return !fills();
}

void Core::fill_at_once(int n) {
    if (is_[n] == Is::Empty) step_[n] = 0;
    if (!port_.found(n)) return;
    set(n, Is::Filling);
    Port::Filled done;
    do done = port_.fill(n, step_[n]++, true);
    while (done == Port::Filled::More);
    set(n, done == Port::Filled::Done ? Is::Own : Is::Half);
    if (is_[n] == Is::Own && std::exchange(unsaved_[n], false)) port_.save(n);
}

// ---- what is for sale

/// Host: what has everybody for sale now, and has anything been sold since the last look?
void Core::look_at_the_books() {
    if (!registry_ || !host_ || !bits_ || !items_) return;
    goods_.clear();
    port_.goods(goods_);
    for (int n = 1; n <= count_; n++) {
        if (!common(n)) continue;
        std::set<rep::EntityId> now;
        whole_[n] = true;
        for (const Good& g : goods_) {
            if (g.store != n) continue;
            if (g.entity != rep::kNoEntity) now.insert(g.entity);
            whole_[n] &= g.thing != 0;
        }
        owed_[n] |= std::any_of(on_sale_[n].begin(), on_sale_[n].end(), [&](rep::EntityId id) { return !now.count(id); });
        on_sale_[n] = std::move(now);
    }
}

/// The game goes by its own list when it writes down what a store has, and when my player's discount changes. Of what stands there for others it knows nothing, and a box that has gone from there breaks
/// it in every frame.
void Core::make_lists(const Moment& m) {
    const bool again = list_again_ > 0 && --list_again_ == 0;
    const bool sells = registry_ && std::any_of(is_ + 1, is_ + 1 + count_, [&](const Is& one) { return common(int(&one - is_)); });
    items_ = m.items;
    if (!again && !(m.in_world && sells)) return;
    if (!m.items) {
        if (again)
            for (int n = 1; n <= count_; n++)
                if (is_[n] == Is::Own) port_.list_what_is_there(n);
        return;
    }
    const u64 version = port_.goods_version();
    if (!again && version == version_) {
        // Something that is left has got its object since.
        if (std::none_of(std::begin(owed_), std::end(owed_), [](bool one) { return one; })) return;
    }
    version_ = version;
    goods_.clear();
    port_.goods(goods_);
    if (host_) look_at_the_books();
    for (int n = 1; n <= count_; n++) {
        if (!common(n) && !(again && is_[n] == Is::Own)) continue;
        things_.clear();
        for (const Good& g : goods_)
            if (g.store == n && g.thing) things_.push_back(g.thing);
        port_.list(n, things_);
        // When it is over everything stands here again.
        const bool whole = again || whole_[n] || COOP_MUT("written_down_with_gaps");
        if (!owed_[n] || !whole || is_[n] != Is::Own || COOP_MUT("sold_and_not_written_down")) continue;
        owed_[n] = false;
        // Who has killed his merchant has given up what he had for sale.
        if (!port_.sells_to_nobody(n) || COOP_MUT("a_dead_merchants_goods_are_kept")) port_.save(n);
    }
}

// ---- the scanners

bool Tills::noted(u32 thing) const {
    return std::any_of(notes_.begin(), notes_.end(), [&](const Note& note) { return note.thing == thing; });
}

void Tills::comes(u32 thing, bool by_itself, double now) {
    std::erase_if(notes_, [&](const Note& note) { return note.thing == thing; });
    notes_.push_back({thing, by_itself && !COOP_MUT("what_falls_there_is_paid_for"), now});
}

bool Tills::stays(Note& note, const Look& look, double now) {
    if (look.gone) return false;
    if (!look.lies) note.lies_since = -1;
    else if (note.lies_since < 0) note.lies_since = now;
    if (look.held || (look.lies && now - note.lies_since >= kLies)) note.falls = false;
    return note.falls || look.in_the_beam || now - note.since < kJustMine;
}

}  // namespace coop::stores
