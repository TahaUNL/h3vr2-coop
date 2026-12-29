#include "game/world/uploads.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::world {

namespace {

constexpr double kSayAgain = 2;      // seconds
constexpr double kLongestPause = 30;

bool contains(std::span<const u16> all, u16 one) { return std::find(all.begin(), all.end(), one) != all.end(); }

rep::FieldId field() { return rep::FieldId(game::run_state::kUploads); }

}  // namespace

void Uploads::session_ended(bool goes_on) {
    leave();
    if (!goes_on || COOP_MUT("the_list_ends_with_the_feature")) {
        mine_.clear();
        return list_.clear();
    }
    // Whoever leaves meanwhile, nobody says so.
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) peer_left(p);
}

void Uploads::begin(rep::Replicator& registry, bool host, rep::EntityId run) {
    leave();
    if (run == rep::kNoEntity) return;
    registry_ = &registry;
    host_ = host;
    run_ = run;
    if (!host_) list_.clear();
    news_ = !host_ || !list_.empty();
    compare_ = host_ && !list_.empty();
    say_again_ = again_ = pause_ = 0;
}

void Uploads::leave() {
    registry_ = nullptr;
    run_ = rep::kNoEntity;
    news_ = compare_ = false;
}

size_t Uploads::size() const {
    size_t n = 0;
    for (const UploadGroup& g : list_) n += g.items.size();
    return n;
}

bool Uploads::listed(u16 item) const {
    return std::any_of(list_.begin(), list_.end(), [&](const UploadGroup& g) { return contains(g.items, item); });
}

void Uploads::add(rep::PeerId who, std::span<const u16> items) {
    for (const u16 item : items) {
        if (listed(item)) continue;
        if (size() >= kMost) {
            COOP_ERROR("world: more was uploaded than the list can hold");
            return;
        }
        auto g = std::find_if(list_.begin(), list_.end(), [&](const UploadGroup& one) { return one.by == who; });
        if (g == list_.end()) g = list_.insert(list_.end(), UploadGroup{who, {}});
        g->items.push_back(item);
        news_ = compare_ = true;
        again_ = pause_ = 0;
    }
}

void Uploads::pressed(std::span<const u16> on_chips, std::span<const u16> new_for_me) {
    if (host_) {
        if (!COOP_MUT("only_what_he_lacked")) add(rep::kHost, on_chips);
        return add(rep::kHost, new_for_me);
    }
    for (const std::span<const u16> items : {on_chips, new_for_me})
        for (const u16 item : items)
            if (!listed(item) && !contains(mine_, item) && mine_.size() < kMost && (items.data() != on_chips.data() || !COOP_MUT("only_what_he_lacked"))) mine_.push_back(item);
    say_again_ = 0;
}

void Uploads::told(Bytes bytes, rep::PeerId who) {
    if (!registry_ || !host_ || who >= rep::kMaxPeers) return;
    std::vector<u16> items;
    if (!read_uploaded(bytes, items)) {
        COOP_WARN("world: what player %d has uploaded cannot be read", int(who));
        return;
    }
    add(who, items);
}

void Uploads::peer_left(rep::PeerId p) {
    if (COOP_MUT("his_number_keeps_his_uploads")) return;
    const auto his = std::find_if(list_.begin(), list_.end(), [&](const UploadGroup& g) { return g.by == p; });
    if (his == list_.end()) return;
    const auto gone = std::find_if(list_.begin(), list_.end(), [](const UploadGroup& g) { return g.by == rep::kNoPeer; });
    if (gone == list_.end()) {
        his->by = rep::kNoPeer;
    } else {
        gone->items.insert(gone->items.end(), his->items.begin(), his->items.end());
        list_.erase(his);
    }
    news_ |= registry_ && host_;
}

void Uploads::changed(const rep::Entity& e) { news_ |= registry_ && !host_ && e.id == run_; }

void Uploads::repaired() {
    news_ |= registry_ != nullptr;
    say_again_ = 0;
}

void Uploads::hear() {
    const rep::Entity* e = registry_->find(run_);
    const Bytes said = e ? e->state(field()) : Bytes{};
    news_ = false;
    list_.clear();
    if (!said.empty() && !read_uploads(said, list_)) {
        COOP_WARN("world: the host's list of uploads cannot be read");
        list_.clear();
    }
    std::erase_if(mine_, [&](u16 item) { return listed(item); });
    compare_ = !list_.empty();
    again_ = pause_ = 0;
}

void Uploads::say(double now) {
    if (host_) {
        bytes_.clear();
        write_uploads(list_, bytes_);
        if (registry_->set_state(run_, field(), bytes_)) news_ = false;
        else if (now >= again_) {
            COOP_ERROR("world: the registry does not take the list of uploads, %d bytes", int(bytes_.size()));
            again_ = now + kLongestPause;
        }
        return;
    }
    if (mine_.empty() || now < say_again_) return;
    bytes_.clear();
    write_uploaded(mine_, bytes_);
    registry_->send_event(rep::kNoEntity, game::kUploaded, bytes_, rep::Audience::host(), rep::Delivery::Ordered);
    // He may be busy with something else than this world, or not have this feature right now.
    say_again_ = COOP_MUT("uploads_are_told_once") ? 1e18 : now + kSayAgain;
}

void Uploads::update(double now, bool out) {
    if (!registry_) return;
    if (news_ && !host_) hear();
    if (!host_ || news_) say(now);
    if (compare_ && out && now >= again_) take(now);
}

/// Nobody, when it was more than one, or when he has gone.
rep::PeerId Uploads::uploaded_by(std::span<const u16> items) const {
    rep::PeerId by = rep::kNoPeer;
    for (const UploadGroup& g : list_) {
        if (std::none_of(items.begin(), items.end(), [&](u16 item) { return contains(g.items, item); })) continue;
        if (by != rep::kNoPeer || g.by == registry_->self()) return rep::kNoPeer;
        by = g.by;
        if (by == rep::kNoPeer) return by;
    }
    return by;
}

void Uploads::take(double now) {
    const auto later = [&] {
        pause_ = std::clamp(pause_ * 2, 1.0, kLongestPause);
        again_ = now + pause_;
    };
    all_.clear();
    for (const UploadGroup& g : list_) all_.insert(all_.end(), g.items.begin(), g.items.end());
    missing_.clear();
    if (!port_.not_uploaded(all_, missing_)) return later();
    if (missing_.empty() && !COOP_MUT("saves_are_written_without_need")) {
        compare_ = false;
        return;
    }
    const int how_many = int(missing_.size());
    const rep::PeerId by = uploaded_by(missing_);

    const game::Applying others;
    // He stands before the button that does it, and it would do nothing else: then he sees it done.
    offered_.clear();
    if (port_.offered(offered_) && !offered_.empty() &&
        (std::all_of(offered_.begin(), offered_.end(), [&](u16 item) { return contains(missing_, item); }) || COOP_MUT("other_chips_come_along")) && port_.press_upload())
        std::erase_if(missing_, [&](u16 item) { return contains(offered_, item); });
    if ((!missing_.empty() || how_many == 0) && !port_.write_down(missing_)) return later();
    compare_ = false;
    pause_ = 0;
    port_.tell_upload(how_many, by);
}

}  // namespace coop::world
