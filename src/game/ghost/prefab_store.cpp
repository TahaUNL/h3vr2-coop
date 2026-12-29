#include "game/ghost/prefab_store.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::ghost {

struct PrefabRef::Entry {
    enum class State : u8 { Loading, Ready, Failed, Gone };

    content::Index item = content::kNone;
    content::Role role = content::Role::Main;
    PrefabSource* source = nullptr;
    PrefabSource::Ticket ticket = 0;
    State state = State::Failed;
    int users = 0;
    int frames_unused = 0;
    double unused_since = 0;
    std::unique_ptr<Template> model;
    bool unreadable = false;
    int tries = 0;
    double try_again = 0;
    double loading_since = -1;  // below 0: not seen loading yet
};

namespace {
constexpr int kMostTries = 3;
constexpr double kFirstPause = 5;  // seconds; four times as long after each further failure
}  // namespace

// ---- PrefabRef

PrefabRef::PrefabRef(std::shared_ptr<Entry> entry) : entry_(std::move(entry)) {
    entry_->users++;
    entry_->frames_unused = 0;
}

void PrefabRef::reset() {
    if (entry_) entry_->users--;
    entry_.reset();
}

bool PrefabRef::ready() const { return entry_ && entry_->state == Entry::State::Ready && !entry_->unreadable; }
bool PrefabRef::failed() const {
    return !entry_ || entry_->unreadable || (entry_->state == Entry::State::Failed && (entry_->tries >= kMostTries || entry_->ticket == 0));
}
PrefabSource::Ticket PrefabRef::ticket() const { return entry_ && entry_->state == Entry::State::Ready ? entry_->ticket : 0; }
const Template* PrefabRef::model() const { return entry_ ? entry_->model.get() : nullptr; }

const Template* PrefabRef::describe() {
    if (!ready() || entry_->model) return model();
    entry_->unreadable = true;  // stays so when the source throws: nobody tries it in every frame then
    entry_->model = entry_->source->describe(entry_->ticket);
    entry_->unreadable = !entry_->model;
    return model();
}

// ---- PrefabStore

PrefabRef PrefabStore::get(content::Index item, content::Role role) {
    using E = PrefabRef::Entry;
    for (auto& entry : entries_)
        if (entry->item == item && entry->role == role) return PrefabRef(entry);
    auto entry = std::make_shared<E>();
    entry->item = item;
    entry->role = role;
    entry->source = &source_;
    entries_.push_back(entry);
    PrefabRef ref(entry);
    entry->tries = 1;
    entry->ticket = source_.begin(item, role);  // may throw: then it has failed
    if (entry->ticket) entry->state = E::State::Loading;
    return ref;
}

/// Its memory goes back to the game, if it has any.
void PrefabStore::forget(PrefabRef::Entry& entry) {
    using S = PrefabRef::Entry::State;
    entry.model.reset();
    const bool loaded = entry.state == S::Ready;
    entry.state = S::Gone;  // first: whatever happens in release(), it is not done twice
    if (loaded) source_.release(entry.ticket);
    if (loaded && COOP_MUT("release_twice")) source_.release(entry.ticket);
}

void PrefabStore::update(double now) {
    using S = PrefabRef::Entry::State;
    int unused = 0;
    for (size_t i = 0; i < entries_.size(); i++) {
        PrefabRef::Entry& e = *entries_[i];
        if (e.state == S::Loading) {
            e.state = S::Failed;  // stays so when the source throws
            if (e.loading_since < 0) e.loading_since = now;
            const auto progress = source_.poll(e.ticket, now - e.loading_since > kLongestLoad && !COOP_MUT("waits_for_ever"));
            e.state = progress == PrefabSource::Progress::Ready ? S::Ready : progress == PrefabSource::Progress::Loading ? S::Loading : S::Failed;
            if (e.state == S::Failed) {
                COOP_WARN("ghost: the prefab of item %d (%d) could not be loaded, try %d", int(e.item), int(e.role), e.tries);
                e.try_again = now + kFirstPause * (1 << (2 * (e.tries - 1)));
            }
        } else if (e.state == S::Failed && e.ticket != 0 && e.users > 0 && e.tries < kMostTries && now >= e.try_again) {
            e.tries++;
            e.loading_since = -1;
            e.ticket = source_.begin(e.item, e.role);
            if (e.ticket) e.state = S::Loading;
        }
        if (e.users > 0) {
            e.frames_unused = 0;
        } else {
            if (e.frames_unused++ == 0) e.unused_since = now;
            unused += e.state == S::Ready;
        }
    }

    // What is loading is waited for: there is no way to stop it.
    const auto may_go = [](const PrefabRef::Entry& e) {
        const bool unused = e.users == 0 && (e.frames_unused > kFramesAfterUse || COOP_MUT("release_in_the_same_frame"));
        return (unused || COOP_MUT("release_while_used")) && e.state != S::Loading;
    };
    while (true) {
        PrefabRef::Entry* oldest = nullptr;
        for (auto& entry : entries_)
            if (may_go(*entry) && (!oldest || entry->unused_since < oldest->unused_since)) oldest = entry.get();
        if (!oldest) break;
        const bool idle = oldest->state != S::Ready;
        if (keeps_ && !idle && unused <= kMostUnused && now - oldest->unused_since < kKeepUnused) break;
        unused -= !idle;
        const auto at = std::find_if(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.get() == oldest; });
        const std::shared_ptr<PrefabRef::Entry> gone = std::move(*at);
        entries_.erase(at);
        forget(*gone);
        if (!idle) break;  // one in a frame: the engine takes its time to throw away a gun
    }
}

void PrefabStore::each(const std::function<void(content::Index, content::Role, int)>& f) const {
    for (const auto& e : entries_)
        if (e->state == PrefabRef::Entry::State::Ready) f(e->item, e->role, e->users);
}

bool PrefabStore::tidy() const {
    return std::none_of(entries_.begin(), entries_.end(), [](const auto& e) { return e->users == 0 || e->state == PrefabRef::Entry::State::Loading; });
}

int PrefabStore::count() const {
    return int(std::count_if(entries_.begin(), entries_.end(), [](const auto& e) {
        return e->state == PrefabRef::Entry::State::Ready || e->state == PrefabRef::Entry::State::Loading;
    }));
}

}  // namespace coop::ghost
