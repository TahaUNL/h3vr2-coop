#include "mod/missing.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

#include "base/bytes.hpp"
#include "base/letters.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::mod {

namespace {

constexpr double kNobodyThere = 60;  // seconds: what was said so shortly before it stood still nobody can have read
constexpr double kPutsItOn = 3;      // and so long he takes to look again
constexpr size_t kLongestName = 12;  // letters: the sentence has to say what to do as well

/// What nobody shares with a headset on which this is off, the most important first. Its place in here is its bit.
struct Entry {
    std::string_view feature, things;
};
constexpr Entry kTable[] = {
    {"items", "guns"}, {"bodies", "bodies"}, {"puppets", "bodies"}, {"local player", "bodies"}, {"enemies", "enemies"}, {"combat", "hits"},
    {"world", "doors"}, {"run", "deaths"},   {"scene", "levels"},   {"ranges", "targets"},      {"sound", "sounds"},
    {"map", "the map"}, {"stores", "shops"},
};

}  // namespace

u16 missed_by_others(std::string_view feature) {
    const auto at = std::find_if(std::begin(kTable), std::end(kTable), [&](const Entry& e) { return e.feature == feature; });
    return at == std::end(kTable) ? u16(0) : u16(1u << (at - std::begin(kTable)));
}

Sentence not_shared(const Lacks& lacks, std::string_view name, letters::Shapes shapes) {
    std::vector<std::string_view> features, things;
    for (size_t i = 0; i < std::size(kTable); i++) {
        if (!(lacks.off >> i & 1)) continue;
        features.push_back(kTable[i].feature);
        if (std::find(things.begin(), things.end(), kTable[i].things) == things.end()) things.push_back(kTable[i].things);
    }
    const std::string what = std::string(things.empty() ? "nothing" : things[0]) + (things.size() < 2 ? "" : " and " + std::string(things.size() == 2 ? things[1] : "more"));
    const std::string with = name.empty() ? "the others" : letters::called(COOP_MUT("long_names_push_it_out") ? std::string(name) : letters::cut(name, kLongestName), shapes);
    const std::string_view where = name.empty() ? "here" : "there";
    const std::string how = lacks.off & ~lacks.for_good ? "Turn on " + std::string(where) + ": Options." : "It cannot run " + std::string(where) + ".";
    return {"Co-op: " + (features.size() == 1 ? std::string(features[0]) : std::to_string(features.size()) + " parts") + " off", "Not shared with " + with + ": " + what + ". " + how};
}

Sentence has_crashed(std::string_view feature) { return {"Co-op: " + std::string(feature) + " off", "The game has crashed in it. Turn on: co-op panel, Options."}; }

void Missing::tell(const Sentence& s, double now) {
    COOP_INFO("%s", s.title.c_str());
    told_at_ = now;
    if (now < looks_at_ && !COOP_MUT("he_reads_while_he_puts_it_on")) again_ = true;
    port_.tell(s);
}

void Missing::first_scene(std::vector<std::string> crashed, double now) {
    crashed_ = std::move(crashed);
    for (const std::string& feature : crashed_) tell(has_crashed(feature), now);
}

void Missing::game_begins(double now) {
    in_game_ = true;
    here_ = {};
    theirs_ = {};
    said_ = {};
    again_ = false;
    // Who opens a game can turn it on before anybody comes. A guest reads it when he is in.
    if (const Lacks mine = port_.mine(); port_.self() == rep::kHost && mine.off) tell(not_shared(mine, ""), now);
}

void Missing::game_ends() { in_game_ = false; }

void Missing::world_opens() {
    if (!COOP_MUT("the_last_words_have_arrived")) said_ = {};
    if (COOP_MUT("the_next_scene_makes_all_new")) here_ = {};
}

void Missing::gone(rep::PeerId p) {
    if (COOP_MUT("a_number_is_always_the_same_player")) return;
    here_[p] = false;
    theirs_[p] = {};
    said_[p].reset();
}

/// `all`: somebody is new, so everybody reads all of it; else only what has not been off before.
void Missing::say(rep::PeerId to, bool all, const Lacks& mine) {
    std::vector<u8> bytes;
    Writer w(bytes);
    w.u16(mine.off);
    w.u16(mine.for_good);
    w.u8(all);
    port_.send(to, bytes);
    said_[to] = mine;
}

void Missing::update(double now) {
    if (again_ && now >= looks_at_) {
        again_ = false;
        say_again(now);
    }
    const rep::PeerId self = port_.self();
    const auto in_world = [&](rep::PeerId p) { return port_.phase(p) == rep::PeerPhase::InWorld; };
    if (!in_game_ || !in_world(self)) return;
    bool somebody_new = false;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (in_world(p) && !std::exchange(here_[p], true)) somebody_new |= p != rep::kHost || self != rep::kHost;
    const Lacks mine = port_.mine();
    const bool all = somebody_new && mine.off;
    if (all && !COOP_MUT("only_the_new_one_reads_it")) tell(not_shared(mine, ""), now);
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (p != self && in_world(p) && (all || said_[p] != mine)) say(p, all, mine);
    if (COOP_MUT("who_still_loads_has_heard_it")) said_.fill(mine);
}

void Missing::heard(rep::PeerId from, Bytes bytes, double now) {
    Reader r(bytes);
    Lacks theirs;
    theirs.off = r.u16();
    theirs.for_good = r.u16();
    const bool all = r.u8() != 0;
    if (!r.done() || from >= rep::kMaxPeers || !in_game_) return;
    Lacks news = theirs;
    if (!all && !COOP_MUT("what_is_known_is_told_again")) news.off &= u16(~theirs_[from].off);  // his player has turned the rest off or on, and I know of it
    theirs_[from] = theirs;
    news.for_good &= news.off;
    if (news.off) tell(not_shared(news, port_.name(from)), now);
}

void Missing::stood_still(double since, double now) {
    if (again_ && COOP_MUT("lifted_is_put_on")) return;
    looks_at_ = now + kPutsItOn;
    if (told_at_ >= since - kNobodyThere && !COOP_MUT("nobody_has_read_it")) again_ = true;
}

void Missing::say_again(double now) {
    if (!in_game_) {
        for (const std::string& feature : crashed_)
            if (port_.off_after_a_crash(feature)) tell(has_crashed(feature), now);
        return;
    }
    if (const Lacks mine = port_.mine(); mine.off) tell(not_shared(mine, ""), now);
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (theirs_[p].off) tell(not_shared(theirs_[p], port_.name(p)), now);
}

}  // namespace coop::mod
