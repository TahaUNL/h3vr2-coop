// The other half of the scribe: bags. One that stands here for somebody else is not built anew when something has come into it or gone out of it, but only that is made or destroyed, by the
// four calls with which the game itself fills a bag from a save (GridStorage.RestoreState).
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/InternalReference_1.hpp"
#include "gen/Footlong/Axis.hpp"
#include "gen/Footlong/Bag.hpp"
#include "gen/Footlong/CompoundObjectState.hpp"
#include "gen/Footlong/CompoundObjectState_ComponentState.hpp"
#include "gen/Footlong/CompoundObjectState_ObjectState.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/FireControlGroup.hpp"
#include "gen/Footlong/SelfLoadingFirearm.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/GridStorage_GridStored.hpp"
#include "gen/Footlong/GridStorage_SavedState.hpp"
#include "gen/Footlong/GridStorage_SavedState_SavedItem.hpp"
#include "gen/Footlong/IStorage.hpp"
#include "gen/Footlong/IStorage_ObjectStorage.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/ObjectSerialization.hpp"
#include "gen/Footlong/PROccludable.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/Pocket_SavedState.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/SavedStateBase.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/SerializableObjectRoot_ObjectEntry.hpp"
#include "gen/Footlong/SpawnedItem.hpp"
#include "gen/Footlong/SpringDamp.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/TimeManager.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Newtonsoft.Json/JsonConvert.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/Vector2Int.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/scribe_jobs.hpp"

#include <utility>

#include "game/applying.hpp"

namespace coop::items {

using il2::alive;

namespace {

constexpr float kFromNearby = 3;  // metres: what comes into a bag from farther away has not been in the hand of who has it
constexpr float kStraight = 0.2f;          // radians: the ways in which something can lie are a right angle apart
constexpr float kFarFromItsPlace = 0.5f;  // metres: no bag is so large. A long gun that the game would lay the other way round is up to a quarter of a metre off
constexpr int kBagInBag = 8;

template <class T>
bool contains(std::span<const T> list, const T& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

/// As the game goes through a group when it writes it down (ObjectSerialization.CollectObjectsRecursively): what this gives has the order of the text.
void collect(g::GameObject* object, g::VirtualRigidbody* own, std::vector<const void*>& seen, std::vector<g::GameObject*>& out) {
    if (!alive(object) || contains<const void*>(seen, il2::native(object))) return;
    seen.push_back(il2::native(object));
    const auto named = [](g::SerializableObjectRoot* root) { return root->_itemDef()._refId.get() && root->_itemDef()._refId->size() > 0; };
    if (auto* root = il2::get_component<g::SerializableObjectRoot>(object); root && root->get_enabled() && named(root)) out.push_back(object);
    const auto all_of = [&](il2::List<g::VirtualRigidbody*>* list) {
        for (int i = 0; list && i < list->size(); i++)
            if (g::VirtualRigidbody* one = (*list)[i].get(); alive(one)) collect(one->get_gameObject(), one, seen, out);
    };
    if (auto* compound = il2::get_component<g::CompoundRigidbody>(object)) return all_of(compound->childBodies().get());
    if (!alive(own)) own = il2::get_component<g::VirtualRigidbody>(object);
    if (!own) return;
    all_of(own->affixedBodies().get());
    all_of(own->jointedBodies().get());
}

/// The items of what is stored as one, in the order in which the game goes through them.
std::vector<Body*> all_in(Things& things, const g::IStorage_ObjectStorage& storage) {
    std::vector<const void*> seen;
    std::vector<g::GameObject*> objects;
    collect(storage.storableRoot.get(), nullptr, seen, objects);
    std::vector<Body*> all;
    for (g::GameObject* object : objects)
        if (Body* b = things.find(things.of(object))) all.push_back(b);
    return all;
}

/// The same in the order of its text. Empty: nothing in there is known to anybody else, and nobody is told that something is there.
std::vector<Body*> in_order(Things& things, const g::IStorage_ObjectStorage& storage) {
    std::vector<Body*> all = all_in(things, storage);
    if (things.more()) std::erase_if(all, [&](const Body* b) { return things.only_here(*b); });
    return all;
}

/// f(grid, number) for the pockets of a bag, and g(storage) for what it has besides, in the order in which its text has them.
template <class F, class G>
void each_store(const Body& bag, F&& f, G&& other) {
    auto* entries = bag.root->Components().get();
    int number = 0;
    for (int i = 0; entries && i < entries->size(); i++) {
        g::Component* target = (*entries)[i] ? (*entries)[i]->Target().get() : nullptr;
        if (!alive(target)) continue;
        if (auto* grid = il2::try_cast<g::GridStorage>(target)) f(grid, number++);
        else if (auto* pocket = il2::try_cast<g::Pocket>(target); pocket && !pocket->virtualPocket()) other(pocket->m_storage());
    }
}
template <class F>
void each_grid(const Body& bag, F&& f) {
    each_store(bag, f, [](g::IStorage_ObjectStorage&) {});
}

/// f(grid, what is stored in it) for each of them. It can be taken out in there.
template <class F>
void each_in(g::GridStorage* grid, F&& f) {
    auto* all = grid->allStored().get();
    for (int i = all ? all->size() : 0; i-- > 0;)
        if (auto* one = (*all)[i].get()) f(one);
}

/// f(Body&, part) for everything that is stored in this, and in that, as Extra::part counts it: behind the group itself, in the order in which the objects begin in the text.
template <class F>
void each_inside(Things& things, const Body& holder, int& part, F&& f, int depth = 0) {
    if (depth >= kBagInBag) return;
    const auto stored = [&](g::IStorage_ObjectStorage& storage) {
        if (!storage.get_Occupied()) return;
        for (Body* b : in_order(things, storage)) {
            const int number = part++;
            f(*b, number);
            each_inside(things, *b, part, f, depth + 1);
        }
    };
    each_store(
        holder,
        [&](g::GridStorage* grid, int) {
            auto* all = grid->allStored().get();
            for (int i = 0; all && i < all->size(); i++)
                if (auto* one = (*all)[i].get()) stored(one->storage());
        },
        stored);
}

}  // namespace

LeftOut::LeftOut(Things& things, const std::vector<Body*>& holders) {
    if (!things.more() || COOP_MUT("it_is_written_what_is_in_there")) return;
    for (const Body* one : holders) look(things, *one, 0);
    for (const auto& root : roots_) root->set_enabled(false);
}

/// A destructor must not throw, and one that stays off would be missing in every save: each for itself.
LeftOut::~LeftOut() {
    for (const auto& root : roots_) {
        try {
            if (g::SerializableObjectRoot* there = root.live()) there->set_enabled(true);
        } catch (const std::exception& e) {
            COOP_ERROR("items: a thing that only this game has is not written down any more: %s", e.what());
        }
    }
}

void LeftOut::look(Things& things, const Body& holder, int depth) {
    if (depth >= kBagInBag) return;
    const auto stored = [&](g::IStorage_ObjectStorage& storage) {
        if (!storage.get_Occupied()) return;
        for (const Body* b : all_in(things, storage)) {
            if (things.only_here(*b)) roots_.push_back(il2::Handle<g::SerializableObjectRoot>(b->root.get()));
            else look(things, *b, depth + 1);
        }
    };
    each_store(
        holder,
        [&](g::GridStorage* grid, int) {
            auto* all = grid->allStored().get();
            for (int i = 0; all && i < all->size(); i++)
                if (auto* one = (*all)[i].get()) stored(one->storage());
        },
        stored);
}

void LeftOut::close_the_gaps(g::CompoundObjectState* state) const {
    if (roots_.empty() || !state || !state->Objects() || COOP_MUT("the_gaps_stay_open")) return;
    for (g::CompoundObjectState_ObjectState* object : *state->Objects()) {
        auto* parts = object ? object->Components().get() : nullptr;
        for (int i = 0; parts && i < parts->size(); i++) {
            g::SavedStateBase* of_it = (*parts)[i] ? (*parts)[i]->State().get() : nullptr;
            if (auto* pocket = il2::try_cast<g::Pocket_SavedState>(of_it)) close_the_gaps(pocket->contents());
            auto* grid = il2::try_cast<g::GridStorage_SavedState>(of_it);
            auto* items = grid ? grid->items().get() : nullptr;
            for (int n = items ? items->size() : 0; n-- > 0;) {
                g::CompoundObjectState* in_there = (*items)[n] ? (*items)[n]->contents().get() : nullptr;
                if (!in_there || !in_there->Objects() || in_there->Objects()->size() == 0) items->RemoveAt(n);
                else close_the_gaps(in_there);
            }
        }
    }
}

namespace {

/// The picture of each thing in a bag glides to its place for a fifth of a second, and the game writes down where it is just now. The others are told where it goes: that is the same in the moment in which it is
/// let go of, afterwards, and on their machines.
class AtRest {
public:
    void of(const Body& bag) {
        each_grid(bag, [&](g::GridStorage* grid, int) {
            each_in(grid, [&](g::GridStorage_GridStored* one) {
                g::GameObject* proxy = one->proxy();
                if (one->alignLerp() >= 1 || !alive(proxy) || COOP_MUT("it_is_written_where_it_glides")) return;
                g::Transform* t = proxy->get_transform();
                was_.push_back({il2::Handle<g::Transform>(t), t->get_localPosition(), t->get_localRotation()});
                t->set_localPosition(one->alignTargetPos());
                t->set_localRotation(one->alignTargetRot());
            });
        });
    }
    ~AtRest() {
        for (const Was& w : was_)
            if (g::Transform* t = w.of.live()) t->set_localPosition(w.p), t->set_localRotation(w.q);
    }

private:
    struct Was {
        il2::Handle<g::Transform> of;
        Vec3 p;
        Quat q;
    };
    std::vector<Was> was_;
};

/// The game lets what a save puts into a bag shrink from its full size into its cell, as if a hand had let go of it there. It has been in there: it lies still from the beginning, and as it was told.
void lie_still(const Body& bag) {
    if (COOP_MUT("things_shrink_into_their_cells")) return;
    each_grid(bag, [&](g::GridStorage* grid, int) {
        each_in(grid, [&](g::GridStorage_GridStored* one) {
            g::GameObject* proxy = one->proxy();
            if (one->alignLerp() >= 1 || !alive(proxy)) return;
            g::Transform* t = proxy->get_transform();
            one->alignTargetPos() = t->get_localPosition();
            one->alignTargetRot() = t->get_localRotation();
            one->alignLerp() = 1;
            const float large = one->alignTargetScl();
            t->set_localScale({large, large, large});
        });
    });
}

/// Into the list of what is drawn in its room: a level has made that once, and what has come into the bag since would be seen through walls.
void draw_in_its_room(const Body& bag) {
    if (auto* shows = il2::get_component<g::PROccludable>(bag.object.get()); shows && !COOP_MUT("bags_are_seen_through_walls")) shows->GetRenderersFromChildren(true);
}

/// The cells that something lies on are small. They get there by a spring that begins anew whenever the bag wakes up: here it has been open before.
void settle_cells(const Body& bag) {
    if (COOP_MUT("cells_shrink_once_more")) return;
    each_grid(bag, [&](g::GridStorage* grid, int) {
        auto* sizes = grid->gridSclSprings().get();
        auto* depths = grid->gridPosSprings().get();
        if (!sizes || !depths) return;
        const g::Vector2Int n = grid->gridSize();
        for (int x = 0; x < std::min(n.m_X, sizes->size(0)); x++)
            for (int y = 0; y < std::min(n.m_Y, sizes->size(1)); y++) {
                bool under = false;
                each_in(grid, [&](g::GridStorage_GridStored* one) {
                    under |= x >= one->min_().m_X && x < one->min_().m_X + one->size().m_X && y >= one->min_().m_Y && y < one->min_().m_Y + one->size().m_Y;
                });
                if (!under) continue;
                sizes->at(x, y)->Reset(g::GridStorage::storedGridScale);
                depths->at(x, y)->Reset(grid->cellSize() * g::GridStorage::storedZOffset);
            }
    });
}

/// None of its scripts has run yet: its hammer would be down and its safety on. False: it has neither.
bool show_its_hammer(const Body& b) {
    auto* gun = il2::get_component<g::SelfLoadingFirearm>(b.object.get());
    if (!gun || !gun->fireControlGroup()) return false;
    gun->fireControlGroup()->UpdateAnimation(0);
    return true;
}

/// The game can have destroyed something in there that others in it were joined to, and leaves the place of that with its picture. Whoever reaches for it gets nothing, and its scripts stumble over it.
void clear_what_is_gone(const Body& bag) {
    if (COOP_MUT("what_is_gone_is_still_seen")) return;
    each_grid(bag, [&](g::GridStorage* grid, int) {
        auto* all = grid->allStored().get();
        bool some = false;
        for (int i = all ? all->size() : 0; i-- > 0;) {
            auto* one = (*all)[i].get();
            if (one && alive(one->storage().storableRoot.get())) continue;
            all->RemoveAt(i);
            if (one) one->storage().Clear(), one->Dispose();
            some = true;
        }
        if (some) grid->UpdateStoredMass();
    });
}

bool same_things(const std::vector<Thing>& a, const std::vector<Thing>& b) { return a.size() == b.size() && std::is_permutation(a.begin(), a.end(), b.begin()); }

bool overlap(const ghost::Lies& a, const ghost::Lies& b) { return a.x < b.x + b.across && b.x < a.x + a.across && a.y < b.y + b.up && b.y < a.y + a.up; }

Extra* find(std::vector<Extra>& all, What what) {
    const auto it = std::find_if(all.begin(), all.end(), [&](const Extra& e) { return e.part == 0 && e.what == what; });
    return it == all.end() ? nullptr : &*it;
}

/// Of the bag itself, but whether it is open or hangs: these come and go.
std::vector<Extra> of_the_bag(std::span<const Extra> all) {
    std::vector<Extra> own;
    for (const Extra& e : all)
        if (e.part == 0 && e.what != What::BagOpen && e.what != What::BagHangs) own.push_back(e);
    return own;
}

}  // namespace

bool Scribe::is_bag(Thing thing) {
    Jobs& j = *jobs_;
    const Body* b = things_.find(thing);
    if (!b) return false;
    j.group.clear();
    things_.group(thing, j.group);
    bool yes = false;
    if (j.group.size() == 1)
        j.guarded("look at a bag", [&] {
            if (!known_of(j.known, j.swept_at, things_, *b).works->bag()) return;
            each_grid(*b, [&](g::GridStorage*, int) { yes = true; });
        });
    return yes;
}

/// What is in it has just been written down, or was built from this.
void Scribe::note_shelf(const Body& bag, const std::string& text, std::span<const Extra> extras) {
    Jobs& j = *jobs_;
    auto shelf = std::make_unique<Shelf>();
    shelf->text = text;
    shelf->extras.assign(extras.begin(), extras.end());
    each_grid(bag, [&](g::GridStorage* grid, int) {
        auto* all = grid->allStored().get();
        for (int i = 0; all && i < all->size(); i++) {
            std::vector<Thing> one;
            for (const Body* b : in_order(things_, (*all)[i]->storage())) one.push_back(b->number);
            if (!one.empty() || !things_.more()) shelf->lies.push_back(std::move(one));
        }
    });
    known_of(j.known, j.swept_at, things_, bag).shelf = std::move(shelf);
}

/// What has lain in it since it was told, or was built from what others had told, is told in the same words. What sleeps in a bag does not know everything about itself, and else the others would lose it.
void Scribe::in_the_same_words(const Body& bag, Payload& p) {
    Jobs& j = *jobs_;
    if (!known_of(j.known, j.swept_at, things_, bag).shelf || COOP_MUT("it_is_told_as_it_sleeps")) return;
    const Shelf* before = shelf_of(bag);
    BagText now;
    if (!before || before->things.empty() || !take_to_pieces(p.text, now)) return;
    std::string text;
    size_t kept = 0, i = 0;
    each_grid(bag, [&](g::GridStorage* grid, int) {
        auto* all = grid->allStored().get();
        for (int n = 0; all && n < all->size() && i < now.things.size(); n++) {
            std::vector<Thing> things;
            for (const Body* b : in_order(things_, (*all)[n]->storage())) things.push_back(b->number);
            if (things.empty() && things_.more()) continue;  // the text does not have it
            const Lying& one = now.things[i++];
            for (const Shelved& was : before->things) {
                if (was.things != things || was.text == one.text || !same_text(was.text, one.text)) continue;
                const size_t from = size_t(one.text.data() - p.text.data());
                text.append(p.text, kept, from - kept);
                text += was.text;
                kept = from + one.text.size();
                break;
            }
        }
    });
    if (kept == 0) return;
    text.append(p.text, kept);
    p.text = std::move(text);
}

/// Null: nobody can say what is in it.
Scribe::Shelf* Scribe::shelf_of(const Body& bag) {
    Jobs& j = *jobs_;
    if (!known_of(j.known, j.swept_at, things_, bag).shelf) {
        // The scene has placed it, and nobody has written it down on this machine.
        std::string text;
        std::vector<Extra> extras;
        const double now = moment();
        AtRest rests;
        rests.of(bag);
        {
            const LeftOut unsaid(things_, {const_cast<Body*>(&bag)});
            g::CompoundObjectState* state = g::ObjectSerialization::SaveObjectState(bag.object, false);
            unsaid.close_the_gaps(state);
            j.to_text(state, text);
        }
        known_of(j.known, j.swept_at, things_, bag).works->read(0, now, extras);
        int part = 1;
        read_inside(bag, part, now, extras);
        note_shelf(bag, text, extras);
    }
    Shelf& shelf = *known_of(j.known, j.swept_at, things_, bag).shelf;
    if (!shelf.read) {
        shelf.read = true;
        if (BagText pieces; take_to_pieces(shelf.text, pieces) && pieces.things.size() == shelf.lies.size()) {
            shelf.rest = std::move(pieces.rest);
            for (size_t i = 0; i < pieces.things.size(); i++) {
                Lying what = pieces.things[i];
                Shelved one{what, std::string(what.text), extras_of(what, shelf.extras), std::move(shelf.lies[i])};
                one.what.text = one.what.pocket = {};
                one.what.first = 0;
                shelf.things.push_back(std::move(one));
            }
        }
        shelf.text.clear();
        shelf.lies.clear();
    }
    return shelf.rest.empty() ? nullptr : &shelf;
}

/// What the game forgets of the things that are stored in it. `part`: the number of the first, and afterwards that of the next one behind them.
void Scribe::read_inside(const Body& holder, int& part, double now, std::vector<Extra>& out) {
    Jobs& j = *jobs_;
    each_inside(things_, holder, part, [&](const Body& b, int number) {
        if (number <= 0xFF && !COOP_MUT("what_is_inside_forgets_it")) known_of(j.known, j.swept_at, things_, b).works->read(u8(number), now, out);
    });
}

/// Into things that have just been made: `extras` count them and what is stored in them in the order of their text.
void Scribe::finish_stored(const std::vector<Body*>& group, std::span<const Extra> extras) {
    int part = 0;
    for (const Body* b : group) {
        write_stored(*b, part++, extras, true);
        lie_still(*b);
        each_inside(things_, *b, part, [&](const Body& in, int number) { lie_still(in), write_stored(in, number, extras, false); });
    }
    for (const Body* b : group)
        if (auto* t = il2::get_component<g::Throwable>(b->object.get()); t && alive(b->body.get())) t->_parentBody() = b->body->parent_backing();
}

/// The same for what is stored in things that were made without it: these are the first `part` numbers.
void Scribe::write_inside(const std::vector<Body*>& group, std::span<const Extra> extras) {
    int part = int(group.size());
    for (const Body* b : group) {
        lie_still(*b);
        each_inside(things_, *b, part, [&](const Body& in, int number) { lie_still(in), write_stored(in, number, extras, false); });
    }
}

/// `awake`: its picture in the bag has not been made yet.
void Scribe::write_stored(const Body& b, int part, std::span<const Extra> extras, bool awake) {
    Jobs& j = *jobs_;
    std::vector<Extra> mine;
    for (Extra e : extras)
        if (e.part == part) mine.push_back(e);
    if (mine.empty() && !awake) return;
    Works& works = *known_of(j.known, j.swept_at, things_, b).works;
    works.settle(mine);
    works.write(mine);
    if (!awake) picture_anew(b);
}

/// The game has made its picture in the bag already, of how the thing was before. It lies there as it did.
void Scribe::picture_anew(const Body& b) {
    std::vector<Body*> joined;
    things_.group(b.number, joined);
    for (const Body* one : joined) {
        g::Storable* storable = one->storable.get();
        g::CompoundRigidbody* compound = alive(storable) ? storable->compound() : nullptr;
        if (alive(compound) && alive(compound->storable_backing().get())) storable = compound->storable_backing();
        auto* grid = alive(storable) && storable->inStorage() ? il2::try_cast<g::GridStorage>(storable->inStorage().get()) : nullptr;
        if (!grid) continue;
        g::GridStorage_GridStored* stored = nullptr;
        each_in(grid, [&](g::GridStorage_GridStored* one) {
            if (il2::native(one->storage().storable.get()) == il2::native(storable)) stored = one;
        });
        if (!stored) return;
        const Vec3 at = stored->alignTargetPos();
        const Quat turned = stored->alignTargetRot();
        grid->RefreshProxy(storable);
        stored->alignTargetPos() = at;
        stored->alignTargetRot() = turned;
        if (g::GameObject* proxy = stored->proxy(); alive(proxy)) proxy->get_transform()->set_localPosition(at), proxy->get_transform()->set_localRotation(turned);
        return;
    }
}

/// A bag that has come along into this scene with my player: the game has made it and all that is in it anew, and the pictures too, before any script had run: with every hammer down and every safety on. He takes it off
/// his back only now, and sees them for the first time. Before it is written down: once, for afterwards it is known what is in it.
void Scribe::see_the_hammers(Thing bag) {
    Jobs& j = *jobs_;
    const Body* b = things_.find(bag);
    if (!b || COOP_MUT("hammers_are_down_in_his_own_bag")) return;
    const game::Applying applying;
    j.guarded("see the hammers in a bag", [&] {
        if (const Jobs::Known& k = known_of(j.known, j.swept_at, things_, *b); !k.works->bag() || k.shelf) return;
        int part = 0;
        each_inside(things_, *b, part, [&](const Body& in, int) {
            if (show_its_hammer(in)) picture_anew(in);
        });
    });
}

void Scribe::put_at_rest(const std::vector<Body*>& group, const std::function<void()>& meanwhile) {
    AtRest rests;
    for (const Body* one : group) {
        rests.of(*one);
        int part = 0;
        each_inside(things_, *one, part, [&](const Body& b, int) { rests.of(b); });
    }
    meanwhile();
}

/// Its things as the content says them, one with each call. `made`: nobody has it yet.
Progress Scribe::change(Filling& f, Body& bag, const Changes& c, const Destroy& destroy) {
    Jobs& j = *jobs_;
    Shelf* shelf = shelf_of(bag);
    if (!shelf) return Progress::Failed;
    if (!same_text(shelf->rest, f.wants.rest) || !same_extras(of_the_bag(shelf->extras), of_the_bag(f.payload.extras))) return Progress::Failed;
    clear_what_is_gone(bag);

    struct Here {
        g::GridStorage* grid;
        g::GridStorage_GridStored* one;
        ghost::Lies at;
        int number;
        std::vector<Thing> things;
        std::vector<Thing> told;  // of these, all that has not been put on them here by my player: of a stack that was there already
        int shelved = -1;    // which entry of the shelf that is
        bool stays = false;  // my player has put it there, and that is not decided
        bool wanted = false;
    };
    std::vector<g::GridStorage*> grids;
    std::vector<Here> here;
    each_grid(bag, [&](g::GridStorage* grid, int number) {
        grids.push_back(grid);
        auto* all = grid->allStored().get();
        for (int i = 0; all && i < all->size(); i++) {
            g::GridStorage_GridStored* one = (*all)[i];
            Here h{grid, one, {{}, one->min_().m_X, one->min_().m_Y, one->size().m_X, one->size().m_Y}, number, {}};
            for (const Body* b : in_order(things_, one->storage())) h.things.push_back(b->number);
            for (Thing t : h.things)
                if (contains(c.in, t)) h.stays = true;
                else h.told.push_back(t);
            here.push_back(std::move(h));
        }
    });

    // What the shelf says is there if all of it still lies there. And also what has come out of it here, as long as nobody knows whether that counts.
    std::vector<bool> counts(shelf->things.size()), less(shelf->things.size());
    const auto stack = [](const Shelved& known) { return known.text.find("\"IsMultiGrab\":true") != known.text.npos; };
    for (size_t e = 0; e < shelf->things.size(); e++) {
        const Shelved& known = shelf->things[e];
        const bool out = std::any_of(known.things.begin(), known.things.end(), [&](Thing t) { return contains(c.out, t); });
        counts[e] = out;
        for (Here& h : here) {
            if (h.shelved >= 0 || h.number != known.what.number) continue;
            const bool rest = (out || stack(known)) && !h.told.empty() && h.at.x == known.what.at.x && h.at.y == known.what.at.y && std::all_of(h.told.begin(), h.told.end(), [&](Thing t) { return contains<Thing>(known.things, t); });
            const bool all = same_things(h.told, known.things) && h.at == known.what.at;
            if (!all && !rest) continue;
            h.shelved = int(e);
            counts[e] = true;
            less[e] = !all && !out;  // what is missing is settled
        }
    }
    std::vector<int> from(f.wants.things.size(), -1);
    std::vector<bool> taken(shelf->things.size());
    for (size_t w = 0; w < f.wants.things.size(); w++)
        for (size_t e = 0; e < shelf->things.size() && from[w] < 0; e++) {
            const Shelved& known = shelf->things[e];
            if (!counts[e] || taken[e] || less[e]) continue;
            Lying as = known.what;
            as.text = known.text;
            if (!same_thing(as, known.extras, f.wants.things[w], f.payload.extras)) continue;
            from[w] = int(e);
            taken[e] = true;
        }
    // Of a stack some have been taken off here, and he has said so of one of them: then what still lies there and what is still asked for is what he has left.
    for (size_t w = 0; w < f.wants.things.size() && !COOP_MUT("stacks_are_made_anew"); w++)
        for (size_t e = 0; e < shelf->things.size() && from[w] < 0; e++) {
            Shelved& known = shelf->things[e];
            const Lying& want = f.wants.things[w];
            if (!counts[e] || taken[e] || known.what.number != want.number || known.what.at.x != want.at.x || known.what.at.y != want.at.y || !stack(known)) continue;
            std::vector<Thing> left;
            bool same = true;
            for (size_t i = 0; i < known.things.size(); i++) {
                const Thing t = known.things[i];
                if (!contains<Thing>(c.out, t) && std::none_of(here.begin(), here.end(), [&](const Here& h) { return h.shelved == int(e) && contains<Thing>(h.told, t); })) continue;
                same = same && same_object(known.text, int(i), want.text, int(left.size()));
                left.push_back(t);
            }
            if (!same || int(left.size()) != want.count) continue;
            from[w] = int(e);
            taken[e] = true;
            known = {want, std::string(want.text), extras_of(want, f.payload.extras), left};
            known.what.text = known.what.pocket = {};
            known.what.first = 0;
            // On a stack to which my player has put something it is turned as he had it in his hand.
            for (const Here& h : here)
                if (h.shelved == int(e)) lie_as_told(*h.one, want.pose);
        }
    for (Here& h : here) h.wanted = h.shelved >= 0 && taken[size_t(h.shelved)];
    // One of a stack is out, and another one is neither there nor in his hand. What of it has to be made is known only when the first one is decided.
    bool waits = false;
    for (size_t e = 0; e < shelf->things.size(); e++)
        for (Thing t : shelf->things[e].things)
            waits |= taken[e] && !contains<Thing>(c.out, t) && std::none_of(here.begin(), here.end(), [&](const Here& h) { return h.shelved == int(e) && contains<Thing>(h.things, t); });

    const auto take_out = [&](Here& h) {
        for (Thing t : h.things) destroy(t);
        h.things.clear();
        j.emptied++;
    };
    const auto forget = [&](const std::vector<int>& gone) {
        std::vector<Shelved> left;
        for (size_t e = 0; e < shelf->things.size(); e++)
            if (!contains<int>(gone, int(e))) left.push_back(std::move(shelf->things[e]));
        shelf->things = std::move(left);
    };

    // The largest first, of those that have been loaded.
    int next = -1;
    const auto area = [&](int w) { return f.wants.things[size_t(w)].at.across * f.wants.things[size_t(w)].at.up; };
    f.fresh.resize(f.wants.things.size());
    for (int w = 0; w < int(from.size()); w++) {
        if (from[size_t(w)] >= 0) continue;
        Filling::Fresh& what = f.fresh[size_t(w)];
        if (!what.asked) {
            what.asked = true;
            each_reference(f.wants.things[size_t(w)].text, [&](std::string_view ref, bool in_a_box) {
                const content::Index i = content::index_of(ref);
                if (g::ItemDef* def = in_a_box ? content::item(i) : nullptr) return what.pictures.push_back(ghost::glue::small_assets().get(def->_icon().get()));
                if (i != content::kNone && !contains<content::Index>(what.items, i)) what.items.push_back(i), what.prefabs.emplace_back(i);
            });
        }
        const bool ready = std::all_of(what.prefabs.begin(), what.prefabs.end(), [](const content::Prefab& p) { return p.ready() || p.failed(); }) &&
                           std::none_of(what.pictures.begin(), what.pictures.end(), [](const auto& p) { return p.busy(); });
        waits |= !ready;
        if (ready && (next < 0 || area(w) > area(next))) next = w;
    }
    if (next >= 0) {
        const Lying& want = f.wants.things[size_t(next)];
        if (want.number >= int(grids.size())) return Progress::Failed;
        // What lies in its place goes in the same moment.
        std::vector<int> gone;
        for (Here& h : here)
            if (!h.wanted && h.number == want.number && overlap(h.at, want.at)) {
                if (h.shelved >= 0) gone.push_back(h.shelved);
                take_out(h);
            }
        forget(gone);
        return put_new(f, grids[size_t(want.number)], want, c, *shelf) ? Progress::More : Progress::Failed;
    }
    for (Here& h : here) {
        if (h.wanted || h.things.empty()) continue;
        if (h.stays) {
            waits |= !h.told.empty();  // what my player has put a shell on has gone: that can be taken away when it is known what becomes of his
            continue;
        }
        const Body* first = things_.find(h.things.front());
        if (first && contains(c.coming, first->def)) {
            waits = true;
            continue;
        }
        if (h.shelved >= 0) forget({h.shelved});
        take_out(h);
        return Progress::More;
    }
    if (waits) return Progress::Working;

    // Written down again it gives the same text.
    for (int number = 0; number < int(grids.size()); number++) {
        auto* all = grids[size_t(number)]->allStored().get();
        int place = 0;
        for (size_t w = 0; all && w < from.size(); w++) {
            if (f.wants.things[w].number != number) continue;
            const ghost::Lies& at = f.wants.things[w].at;
            for (int i = place; i < all->size(); i++) {
                g::GridStorage_GridStored* one = (*all)[i];
                if (one->min_().m_X != at.x || one->min_().m_Y != at.y) continue;
                g::GridStorage_GridStored* other = (*all)[place];
                (*all)[place] = one;
                (*all)[i] = other;
                place++;
                break;
            }
        }
    }
    // What is not in it any more has no place on the shelf.
    size_t entry = 0;
    std::erase_if(shelf->things, [&](const Shelved& known) { return !taken[entry++] && std::none_of(known.things.begin(), known.things.end(), [&](Thing t) { return contains(c.out, t) || contains(c.in, t); }); });
    Extra* open = find(f.payload.extras, What::BagOpen);
    Extra* hangs = find(f.payload.extras, What::BagHangs);
    known_of(j.known, j.swept_at, things_, bag).works->bag_is(c.open == Changes::Open::ByContent ? open && open->value != 0 : c.open == Changes::Open::Yes, hangs && hangs->value != 0, c.open == Changes::Open::AsItIs);
    shelf->extras = of_the_bag(f.payload.extras);
    draw_in_its_room(bag);
    return Progress::Done;
}

/// How large the game makes it depends on the way in which it lies, and that on which side of it is the flat one. Of joined things it asks the largest, and among equal ones the first: that is another one after they
/// have been written down.
void Scribe::fit_as_told(g::GridStorage_GridStored& stored, g::Transform& proxy, Quat told) {
    if (angle_between(stored.alignTargetRot(), told) < kStraight || COOP_MUT("it_lies_on_another_side")) return;
    const g::Axis own = stored.flatAxis();
    const Quat pocket = il2::fast::pose(proxy.get_parent()).q;
    const auto lies = [&](g::Axis flat) {
        stored.flatAxis() = flat;
        proxy.set_rotation(normalized(pocket * told));  // it is turned to the nearest of the straight ways
        stored.UpdateTransforms();
        return angle_between(stored.alignTargetRot(), told) < kStraight;
    };
    for (g::Axis flat : {own, g::Axis::X, g::Axis::Y, g::Axis::Z})
        if (lies(flat)) return;
    lies(own);
}

void Scribe::lie_as_told(g::GridStorage_GridStored& stored, const Pose& told) {
    if (!alive(stored.proxy())) return;
    g::Transform* proxy = stored.proxy()->get_transform();
    const Quat turned = normalized(told.q);
    fit_as_told(stored, *proxy, turned);
    if (distance(stored.alignTargetPos(), told.p) >= kFarFromItsPlace) return;
    stored.alignTargetPos() = told.p;
    stored.alignTargetRot() = turned;
    if (stored.alignLerp() >= 1) proxy->set_localPosition(told.p), proxy->set_localRotation(turned);
}

/// One thing, or a stack, into its place.
bool Scribe::put_new(Filling& f, g::GridStorage* grid, const Lying& want, const Changes& c, Shelf& shelf) {
    Jobs& j = *jobs_;
    const int first_new = spawned_count();
    const game::Applying applying;
    things_.made.clear();
    things_.building = true;
    std::vector<Born> born;
    Shelved one{want, std::string(want.text), extras_of(want, f.payload.extras), {}};
    one.what.text = one.what.pocket = {};
    one.what.first = 0;
    std::vector<Body*> bodies;
    const bool good = j.guarded("put a thing into a bag", [&] {
        g::CompoundObjectState* state = j.from_text(one.text);
        if (!state || !state->Objects() || state->Objects()->size() == 0) il2::fail("there is nothing in it");
        const Pose pocket = il2::fast::pose(grid->get_transform());
        il2::Array<g::GameObject*>* objects = g::ObjectSerialization::RestoreObjects(state, grid->get_transform()->TransformPoint(want.pose.p), normalized(pocket.q * normalized(want.pose.q)));
        for (int i = 0; i < objects->size(); i++) {
            if (!alive((*objects)[i].get())) il2::fail("the game has not made part %d of %d", i, objects->size());
            bodies.push_back(&things_.add((*objects)[i]));
        }
        for (g::GameObject* object : things_.made)
            if (alive(object) && il2::get_component<g::SerializableObjectRoot>(object)) {
                const Body& b = things_.add(object);
                born.push_back({b.number, b.def, Origin::Play, 0, 0});
            }
        finish_stored(bodies, one.extras);
        // Its picture in the bag is taken now, before any of its scripts has run: the hammer would be down and the safety on.
        if (!COOP_MUT("hammers_are_down_in_there"))
            for (const Body* b : bodies) show_its_hammer(*b);
        g::Storable* storable = g::IStorage::GetDeserializedStorable(objects);
        if (!alive(storable)) il2::fail("it cannot be stored");
        // It comes from where somebody has just had it, else it is there as if it had always been.
        const Body* leads = things_.find(things_.of(storable));
        const auto was = std::find_if(c.went.begin(), c.went.end(), [&](const Went& w) { return leads && w.def == leads->def && distance(w.at.p, pocket.p) < kFromNearby; });
        const Pose beside = leads ? relative(il2::fast::pose(leads->transform.get()), il2::fast::pose(outermost(*leads)->get_transform())) : Pose{};
        storable->ForceMultiGrabToInventoryPose();
        grid->StoreInGrid(storable, {want.at.x, want.at.y}, {want.at.across, want.at.up}, false, COOP_MUT("things_shrink_into_their_cells"));
        auto* all = grid->allStored().get();
        g::GridStorage_GridStored* stored = (*all)[all->size() - 1];
        g::GameObject* proxy = stored->proxy();
        if (!alive(proxy)) return;
        // It lies as it does in his. The game would come to the same by itself, but for a stack to which something was added in there: that keeps the way in which the first of it was turned.
        lie_as_told(*stored, want.pose);
        if (was == c.went.end()) return;
        // GridStored.StartEaseIn, but only now: the game turns it to the nearest of the straight ways from how it is held, and that need not be the one in which it lies in his bag.
        const Pose start = was->at * beside;
        stored->alignStartPos() = grid->get_transform()->InverseTransformPoint(start.p);
        stored->alignStartRot() = normalized(inverse(pocket.q) * start.q);
        stored->alignStartScl() = 1 / std::max(grid->get_transform()->get_lossyScale().x, 0.01f);
        stored->alignLerp() = 0;
        proxy->get_transform()->set_localPosition(stored->alignStartPos());
        proxy->get_transform()->set_localRotation(stored->alignStartRot());
        const float large = stored->alignStartScl();
        proxy->get_transform()->set_localScale({large, large, large});
    });
    things_.building = false;
    if (!good) {
        j.failed++;
        for (const Born& b : born)
            if (std::none_of(bodies.begin(), bodies.end(), [&](const Body* one) { return one->number == b.thing; })) things_.forget(b.thing);
        clear_away(first_new, bodies);
        return false;
    }
    things_.made.clear();
    std::vector<Born>& all = f.made ? f.born : things_.born;
    all.insert(all.end(), born.begin(), born.end());
    for (const Body* b : bodies) one.things.push_back(b->number);
    shelf.things.push_back(std::move(one));
    j.filled++;
    return true;
}

/// The mod's own bag, on rails or parked, becomes what this content says.
Progress Scribe::follow(u32 id, Thing thing, const Changes& c, const Destroy& destroy) {
    Jobs& j = *jobs_;
    const auto end = [&](Progress p) {
        std::erase_if(j.jobs, [&](const Jobs::Job& job) { return job.id == id; });
        return p;
    };
    Body* bag = things_.find(thing);
    if (!bag || !is_bag(thing)) return end(Progress::Failed);
    auto at = std::find_if(j.jobs.begin(), j.jobs.end(), [&](const Jobs::Job& job) { return job.id == id; });
    if (at == j.jobs.end()) {
        auto f = std::make_unique<Filling>();
        if (!j.coder.read(c.order.payload, f->payload) || f->payload.plain || !take_to_pieces(f->payload.text, f->wants)) return Progress::Failed;
        Jobs::Job job;
        job.id = id;
        job.bag = std::move(f);
        j.jobs.push_back(std::move(job));
        at = j.jobs.end() - 1;
    }
    if (busy()) return Progress::Working;
    Progress p = Progress::Failed;
    if (!j.guarded("change a bag", [&] { p = change(*at->bag, *bag, c, destroy); })) p = Progress::Failed;
    if (p == Progress::Done) j.followed++;
    if (p == Progress::Done || p == Progress::Failed) return end(p);
    return p;
}

/// A new one that has been made without what is in it.
Progress Scribe::fill(u32 id, const BuildOrder& order, std::vector<Thing>& out, const Destroy& destroy) {
    Jobs& j = *jobs_;
    const auto at = std::find_if(j.jobs.begin(), j.jobs.end(), [&](const Jobs::Job& job) { return job.id == id; });
    if (busy()) return Progress::Working;
    Filling& f = *at->bag;
    Body* bag = things_.find(f.made);
    Progress p = Progress::Failed;
    if (bag && !j.guarded("fill a bag", [&] { p = change(f, *bag, {order, {}, {}, {}, {}, {}}, destroy); })) p = Progress::Failed;
    if (p == Progress::Working || p == Progress::More) return p;
    if (p == Progress::Done) {
        out.push_back(f.made);
        things_.born.insert(things_.born.end(), f.born.begin(), f.born.end());
        j.unfinished.push_back(f.made);
        j.built++;
    } else if (bag) {
        j.failed++;
        destroy(f.made);
    }
    j.jobs.erase(at);
    return p;
}

// ---- hands in it

bool Scribe::lay_of(Thing thing, Thing what, Lay& out, std::vector<Thing>& all) {
    Jobs& j = *jobs_;
    const Body* bag = things_.find(thing);
    bool known = false;
    all.clear();
    if (bag)
        j.guarded("see where a thing was in a bag", [&] {
            const Shelf* shelf = shelf_of(*bag);
            if (!shelf) return;
            for (const Shelved& one : shelf->things) {
                if (!contains<Thing>(one.things, what)) continue;
                std::vector<Thing> there;
                each_grid(*bag, [&](g::GridStorage* grid, int) {
                    each_in(grid, [&](g::GridStorage_GridStored* stored) {
                        for (const Body* b : in_order(things_, stored->storage())) there.push_back(b->number);
                    });
                });
                // Of the same stack he can have asked for some already.
                std::vector<Thing> before;
                for (const Jobs::Taken& t : j.taken)
                    if (!contains<Thing>(t.things, what))
                        for (Thing m : t.things)
                            if (contains<Thing>(one.things, m) && !contains<Thing>(there, m)) before.push_back(m);
                for (Thing t : one.things)
                    if (!contains<Thing>(there, t) && !contains<Thing>(before, t) && things_.find(t)) all.push_back(t);
                const Body* first = all.empty() ? nullptr : things_.find(all.front());
                if (!first || all.size() > 0xFF) return;
                const bool off_a_stack = all.size() < one.things.size();
                out = {u8(one.what.number), u8(one.what.at.x), u8(one.what.at.y), first->def, u8(all.size()), off_a_stack && all.size() == 1};
                // The trigger takes one off a stack, and the hand the rest of it. If there is less of it for another reason nobody can say what he should give.
                const bool all_known = std::all_of(one.things.begin(), one.things.end(), [&](Thing t) { return contains<Thing>(there, t) || contains<Thing>(before, t) || contains<Thing>(all, t); });
                if (off_a_stack && all.size() != 1 && !all_known) return;
                if (j.taken.size() > 16) j.taken.erase(j.taken.begin());
                j.taken.push_back({one, all, off_a_stack});
                known = true;
                return;
            }
        });
    return known;
}

bool Scribe::as_told(const std::vector<Thing>& all, const Content& content) {
    Jobs& j = *jobs_;
    Payload& told = j.before;
    if (all.empty() || !j.coder.read(content.payload, told)) return false;
    const auto taken = std::find_if(j.taken.rbegin(), j.taken.rend(), [&](const Jobs::Taken& one) { return contains<Thing>(one.things, all.front()); });
    if (taken == j.taken.rend()) return false;
    const Shelved& was = taken->was;
    const Body* first = things_.find(all.front());
    if (!first) return false;
    // Rounds of one stack are all the same, whichever of them he has given.
    const bool stack = was.text.find("\"IsMultiGrab\":true") != was.text.npos;
    bool same = false;
    j.guarded("compare what has come out of a bag", [&] {
        if (told.plain) {
            const auto* round = il2::get_component<g::Round>(first->object.get());
            same = all.size() == 1 && (stack || first->root->get_InstanceSeed() == told.seed) && (!round || !told.spent) && (stack || same_extras(was.extras, told.extras));
        } else if (stack) {
            const auto at = std::find(was.things.begin(), was.things.end(), all.front());
            same = all.size() == 1 && at != was.things.end() && same_object(was.text, int(at - was.things.begin()), told.text);
        } else {
            same = all.size() == was.things.size() && (COOP_MUT("guns_that_break_open_are_others") ? same_text(was.text, told.text) : same_group(was.text, told.text)) && same_extras(was.extras, told.extras);
        }
    });
    if (!same) j.others++;
    return same && !COOP_MUT("it_is_never_the_same");
}

bool Scribe::lies_in(const std::vector<Thing>& all, const Content& content) {
    Jobs& j = *jobs_;
    BagText pieces;
    if (!j.coder.read(content.payload, j.before) || j.before.plain || !take_to_pieces(j.before.text, pieces)) return false;
    const auto taken = std::find_if(j.taken.rbegin(), j.taken.rend(), [&](const Jobs::Taken& one) { return one.things == all; });
    if (taken == j.taken.rend()) return false;
    return std::any_of(pieces.things.begin(), pieces.things.end(), [&](const Lying& one) {
        const Lying& at = taken->was.what;
        if (one.number != at.number || one.at.x != at.at.x || one.at.y != at.at.y) return false;
        if (same_text(one.text, taken->was.text)) return true;
        // One off a stack: whether it is one or two more of them does not matter.
        const std::string_view def = one.text.substr(0, one.text.find("\"Transform\""));
        return taken->one && !def.empty() && taken->was.text.starts_with(def);
    });
}

bool Scribe::laid(Thing thing, Thing what, Into& out, bool& stack) {
    Jobs& j = *jobs_;
    const Body* bag = things_.find(thing);
    bool there = false;
    if (bag)
        j.guarded("see where a thing was put in a bag", [&] {
            Shelf* shelf = shelf_of(*bag);
            each_grid(*bag, [&](g::GridStorage* grid, int number) {
                each_in(grid, [&](g::GridStorage_GridStored* one) {
                    std::vector<Body*> all = in_order(things_, one->storage());
                    if (there || std::none_of(all.begin(), all.end(), [&](const Body* b) { return b->number == what; })) return;
                    there = true;
                    stack = one->storage().isMultiGrab;
                    out.pocket = u8(number);
                    out.x = u8(one->min_().m_X), out.y = u8(one->min_().m_Y), out.across = u8(one->size().m_X), out.up = u8(one->size().m_Y);
                    out.turned = one->alignTargetRot();
                    if (!shelf) return;
                    // As if it had been built from what its owner will write about it.
                    Shelved entry;
                    entry.what.number = number;
                    entry.what.at = {{}, out.x, out.y, out.across, out.up};
                    entry.what.pose = {one->alignTargetPos(), one->alignTargetRot()};
                    int part = 0;
                    const double now = moment();
                    for (const Body* b : all) {
                        entry.things.push_back(b->number);
                        known_of(j.known, j.swept_at, things_, *b).works->read(u8(part++), now, entry.extras);
                        read_inside(*b, part, now, entry.extras);
                    }
                    entry.what.count = part;
                    put_at_rest(all, [&] { j.to_text(g::ObjectSerialization::SaveObjectState(one->storage().storableRoot, false), entry.text); });
                    shelf->things.push_back(std::move(entry));
                });
            });
        });
    return there;
}

bool Scribe::put_in(Thing thing, Thing what, const Into& at) {
    Jobs& j = *jobs_;
    const Body* bag = things_.find(thing);
    const Body* body = things_.find(what);
    if (!bag || !body) return false;
    bool in = false;
    const game::Applying applying;
    j.guarded("put a thing into a bag", [&] {
        g::Storable* storable = body->storable.get();
        if (g::VirtualRigidbody* own = body->body.get(); alive(own) && alive(own->parent_backing().get()) && alive(own->parent_backing()->storable_backing().get())) storable = own->parent_backing()->storable_backing();
        if (!alive(storable) || storable->inStorage()) return;
        // It can have been made in this very frame, and its picture in the bag is taken now.
        std::vector<Body*> joined;
        things_.group(what, joined);
        if (!COOP_MUT("his_hammer_is_down_in_my_bag"))
            for (const Body* one : joined) show_its_hammer(*one);
        std::vector<g::GridStorage*> grids;
        each_grid(*bag, [&](g::GridStorage* grid, int) { grids.push_back(grid); });
        g::GridStorage* grid = at.pocket < grids.size() ? grids[at.pocket] : nullptr;
        if (grid) {
            g::GridStorage_GridStored* same = nullptr;
            each_in(grid, [&](g::GridStorage_GridStored* one) {
                if (one->min_().m_X == at.x && one->min_().m_Y == at.y && one->storage().CanAddToStack(storable)) same = one;
            });
            const g::Vector2Int from{at.x, at.y}, size{at.across, at.up}, whole = grid->gridSize();
            if (same) {
                grid->AddToStack(storable, same, false);
            } else if (at.x + at.across <= whole.m_X && at.y + at.up <= whole.m_Y && !grid->CheckOverlap(from, size)) {
                // Turned as he has put it there: the game takes the nearest of the straight ways.
                g::Transform* top = storable->get_transform();
                il2::fast::set_pose(top, {il2::fast::position(top), normalized(il2::fast::pose(grid->get_transform()).q * at.turned)});
                storable->ForceMultiGrabToInventoryPose();
                grid->StoreInGrid(storable, from, size, false, true);
            }
        }
        // His other hand has just filled that place.
        for (g::GridStorage* any : grids)
            if (!il2::fast::active_in_hierarchy(body->object.get())) break;
            else any->DumpStore(storable, false, 0, 0);
        in = !il2::fast::active_in_hierarchy(body->object.get());
    });
    return in;
}

bool Scribe::lies_at(Thing thing, const Lay& at, std::vector<Thing>& out) {
    Jobs& j = *jobs_;
    const Body* bag = things_.find(thing);
    out.clear();
    bool right = false;
    if (bag)
        j.guarded("look into a cell of a bag", [&] {
            each_grid(*bag, [&](g::GridStorage* grid, int number) {
                if (number != at.pocket) return;
                each_in(grid, [&](g::GridStorage_GridStored* one) {
                    if (one->min_().m_X != at.x || one->min_().m_Y != at.y) return;
                    for (const Body* b : in_order(things_, one->storage())) out.push_back(b->number);
                    const Body* first = out.empty() ? nullptr : things_.find(out.front());
                    right = first && first->def == at.def && (at.one || out.size() == at.many);
                });
            });
        });
    if (!right) out.clear();
    return right;
}

void Scribe::keep_the_order(const std::vector<Thing>& all) {
    Jobs& j = *jobs_;
    if (all.size() < 2) return;
    std::vector<Thing> numbers = all;
    std::sort(numbers.begin(), numbers.end());
    for (size_t i = 0; i < all.size(); i++)
        if (const Body* b = things_.find(all[i])) j.guarded("keep the order of a group", [&] { known_of(j.known, j.swept_at, things_, *b).order = numbers[i]; });
}

// ---- open and shut

bool Scribe::opened(Thing thing, Opened& out) {
    Jobs& j = *jobs_;
    const Body* b = things_.find(thing);
    bool yes = false;
    if (b) j.guarded("look at a bag", [&] { yes = known_of(j.known, j.swept_at, things_, *b).works->opened(out); });
    return yes;
}

void Scribe::show_open(Thing thing, const Opened& now, bool held, bool at_once) {
    Jobs& j = *jobs_;
    const Body* b = things_.find(thing);
    if (!b) return;
    const game::Applying applying;
    j.guarded("open or shut a bag", [&] {
        Works& works = *known_of(j.known, j.swept_at, things_, *b).works;
        works.show_open(now, held, at_once);
        if (at_once) settle_cells(*b);
        if (now.open) draw_in_its_room(*b);
        if (works.folds() && !contains<Thing>(j.folding, thing)) j.folding.push_back(thing);
    });
}

void Scribe::is_in_no_hand(Thing thing) {
    Jobs& j = *jobs_;
    if (const Body* b = things_.find(thing)) j.guarded("put a bag down", [&] { known_of(j.known, j.swept_at, things_, *b).works->in_no_hand(); });
}

bool Scribe::folds(Thing thing) { return contains<Thing>(jobs_->folding, thing); }

/// What the game's own Bag.Update does for a bag of my player's. For this one the mod does it: that one would end with a sound that its owner has made already.
void Scribe::fold() {
    Jobs& j = *jobs_;
    if (j.folding.empty()) return;
    const game::Applying applying;
    float dt = 0;
    j.guarded("ask for the time", [&] { dt = g::TimeManager::get_InteractionDeltaTime(); });
    std::erase_if(j.folding, [&](Thing t) {
        const Body* b = things_.find(t);
        bool more = false;
        if (b)
            j.guarded("unfold a bag", [&] {
                more = known_of(j.known, j.swept_at, things_, *b).works->fold(dt);
                if (!more) draw_in_its_room(*b);
            });
        return !more;
    });
}

}  // namespace coop::items
