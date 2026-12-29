// Which prefabs are in memory, and for how long. Meshes and materials of a prefab vanish when it is given back to the
// game, so that must not happen while anything shows them, and giving it back twice is an error. Both are decided here.
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "game/content.hpp"
#include "game/ghost/template.hpp"

namespace coop::ghost {

/// The game's loader. A ticket is one prefab that is loaded or on its way.
class PrefabSource {
public:
    using Ticket = u32;  // 0: none
    enum class Progress : u8 { Loading, Ready, Failed };

    /// Starts to load in the background. 0: the item has no such prefab.
    virtual Ticket begin(content::Index item, content::Role role) = 0;
    /// After Failed the ticket means nothing any more. `insist`: it takes too long, a load that dies in the game never
    /// says so. Then it has to be finished now, also if the game stands still for it.
    virtual Progress poll(Ticket, bool insist) = 0;
    /// Reads the prefab. Only while it is Ready.
    virtual std::unique_ptr<Template> describe(Ticket) = 0;
    /// Gives it back. Exactly once for each ticket that has become Ready.
    virtual void release(Ticket) = 0;

protected:
    ~PrefabSource() = default;
};

/// One user of a prefab. All users of the same prefab share it.
class PrefabRef {
public:
    PrefabRef() = default;
    ~PrefabRef() { reset(); }
    PrefabRef(PrefabRef&& other) noexcept : entry_(std::move(other.entry_)) {}
    PrefabRef& operator=(PrefabRef&& other) noexcept {
        if (this != &other) reset(), entry_ = std::move(other.entry_);
        return *this;
    }
    void reset();

    explicit operator bool() const { return entry_ != nullptr; }
    bool ready() const;
    /// It will never be ready, or cannot be read.
    bool failed() const;
    /// 0 until ready().
    PrefabSource::Ticket ticket() const;
    /// Null until describe() was called.
    const Template* model() const;
    /// Reads the prefab unless that was done already: some work, so not for many in one frame. Only while ready().
    const Template* describe();

private:
    friend class PrefabStore;
    struct Entry;
    explicit PrefabRef(std::shared_ptr<Entry> entry);
    std::shared_ptr<Entry> entry_;
};

class PrefabStore {
public:
    /// The source must outlive the store. The store itself lives as long as the game: when it is destroyed it gives
    /// nothing back.
    explicit PrefabStore(PrefabSource& source) : source_(source) {}
    PrefabStore(const PrefabStore&) = delete;
    PrefabStore& operator=(const PrefabStore&) = delete;

    PrefabRef get(content::Index item, content::Role role = content::Role::Main);

    /// Once per frame. `now`: seconds.
    void update(double now);
    /// Prefabs that nobody uses stay for a while, because what was in a hand comes back into a hand. After this they
    /// don't, until keep_unused(true).
    void keep_unused(bool on) { keeps_ = on; }

    /// Loaded, or on their way.
    int count() const;
    /// Everybody that is loaded, and how many use it.
    void each(const std::function<void(content::Index, content::Role, int users)>& f) const;
    /// Nothing is here that nobody uses: update() has nothing to give back.
    bool tidy() const;

private:
    void forget(PrefabRef::Entry& entry);

    PrefabSource& source_;
    std::vector<std::shared_ptr<PrefabRef::Entry>> entries_;
    bool keeps_ = true;
};

/// How long and how many. A gun with its textures can take 50 MB.
inline constexpr double kKeepUnused = 60;
inline constexpr int kMostUnused = 12;
/// Objects that are destroyed in a frame are gone at its end; the prefab goes this many frames after its last user.
inline constexpr int kFramesAfterUse = 2;
/// Seconds to wait before the source has to insist.
inline constexpr double kLongestLoad = 10;

}  // namespace coop::ghost
