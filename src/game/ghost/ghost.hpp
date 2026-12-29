// Pictures of items that somebody else holds, and of what is worn on a body: meshes and materials, no scripts, no
// colliders, no bodies (docs/ITEMS.md, section 3). One ghost is one item: a magazine in a gun has its own.
//
// On the owner's machine a LookWriter reads the real object and writes the fields kMeta, kRound, kPart (streams),
// kLook and kSeats (state) of its entity. Everybody else feeds them to a Ghost. The place of the item in the world is
// not part of this: whoever makes a ghost puts it somewhere in every frame.
#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>

#include "base/math.hpp"
#include "game/content.hpp"
#include "game/ghost/frames.hpp"
#include "rep/interp.hpp"
#include "rep/types.hpp"

namespace game {
struct GameObject;
struct Transform;
}  // namespace game

namespace coop::rep {
struct Entity;
}

namespace coop::ghost {

class Ghost {
public:
    /// Starts to load what it needs. Nothing is drawn before show(true).
    explicit Ghost(content::Index item);
    ~Ghost();
    Ghost(const Ghost&) = delete;
    Ghost& operator=(const Ghost&) = delete;

    content::Index item() const;

    // ---- how it looks
    /// Its first picture, from the real object that stands here (the root object of this one item). It counts until
    /// the owner's fields are complete. Again for a ghost that is used again after the item has lain free.
    void fill_from(::game::GameObject* live);
    /// For a text on it that says something else to my player than to its owner, like a price: changed before it is drawn.
    void reword(std::function<void(std::string& text)>);
    /// Reads all fields: for a new ghost, and after owner_changed, refused and resynced. What was shown stays until
    /// the new fields are complete. From now on it builds itself in small steps in the background.
    void read(const rep::Entity&);
    /// From the callbacks of the same names. Fields that are not about looks are ignored.
    void streamed(const rep::Entity&, rep::FieldId);
    void state_changed(const rep::Entity&, rep::FieldId);

    /// The prefab is in memory.
    bool ready() const;
    /// Everything that is needed to show it is there, from now on it can take the place of the real object. Stays
    /// true.
    bool complete() const;
    /// It will never be ready: the prefab is missing or broken.
    bool failed() const;

    // ---- in every frame while it is shown
    /// Moves the parts to where they were at this moment of the owner: app::registry().playback(owner).
    void update(const rep::Playback&);
    /// Pose of the item in the world, and one scale for all of it (less than 1 in a small pocket).
    void place(const Pose& world, float scale = 1);
    /// Has no effect before complete().
    void show(bool);
    bool shown() const;

    // ---- a bag
    /// It is one, and it is seen open.
    bool opened() const;
    /// What lies in its pockets, and whether it hangs in the air: the frames of an open one say it.
    void lies_in(std::vector<Lies>, bool hangs);

    // ---- for others
    /// As placed last.
    const Pose& pose() const;
    /// Its own object, at pose(). Null until complete().
    ::game::Transform* transform() const;
    /// An object that follows the muzzle, +z in the direction of the shot: of a gun for each barrel, of a muzzle
    /// device behind it. For flashes and for the sound of the shot. What hangs on it does not die with the ghost: it
    /// stays for some seconds. Null: this item has no such barrel, or the ghost is not complete.
    ::game::Transform* muzzle(int barrel = 0);
    /// For what its definitions say (sounds, flashes). Null until ready(), valid as long as the ghost lives.
    ::game::GameObject* prefab() const;

private:
    struct Body;
    std::unique_ptr<Body> body_;
};

/// The owner's side. One for each item in my hands and slots (on the host also: in the hands and on the bodies of
/// enemies), made when it comes there and destroyed when it leaves or is no longer mine.
class LookWriter {
public:
    explicit LookWriter(rep::EntityId entity, content::Index item);
    ~LookWriter();
    LookWriter(const LookWriter&) = delete;
    LookWriter& operator=(const LookWriter&) = delete;

    /// Once per network tick, at the end of the frame. `live`: the root object of this item, not of its group. Writes
    /// what the others do not know yet. False: the object is gone, or nothing could be written.
    bool write(::game::GameObject* live);
    /// Before it is destroyed, when the item leaves my hands and slots and stays mine: the others keep the last
    /// picture until they have the real object.
    void stop();
    /// After refused() or resynced(), when the entity is still mine: the registry may say something else than what was
    /// written.
    void restart();

private:
    struct Body;
    std::unique_ptr<Body> body_;
};

/// The hard parts of something that is worn (helmet, glasses, backpack) as copies that are only drawn.
class StaticGhost {
public:
    explicit StaticGhost(content::Index wearable);
    ~StaticGhost();
    StaticGhost(const StaticGhost&) = delete;
    StaticGhost& operator=(const StaticGhost&) = delete;

    bool ready() const;
    bool failed() const;
    /// Hangs each part under its link. `links`: from the feet up, as in SosigWearable.HardAttach.Link; null for a link
    /// that is not there. Again after the body was rebuilt. False: not ready.
    bool attach(std::span<::game::Transform* const> links, int layer = 0);
    void show(bool);

private:
    struct Body;
    std::unique_ptr<Body> body_;
};

}  // namespace coop::ghost
