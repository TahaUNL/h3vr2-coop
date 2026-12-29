// What the two halves of the scribe have in common (scribe.cpp, scribe_bags.cpp). Behind the headers of the game and the layer.
#pragma once

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/content/loading.hpp"
#include "game/ghost/glue/small_assets.hpp"
#include "game/items/glue/extras.hpp"
#include "game/items/glue/scribe.hpp"
#include "game/items/glue/scribe_text.hpp"
#include "game/items/inside.hpp"
#include "game/items/payload.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::items {

namespace g = ::game;

/// Host time while there is a session, for fuses.
inline double moment() { return mod::app::role() == mod::app::Role::None ? mod::app::frame().now : mod::app::registry().host_time(); }

/// All reference ids in a save text: what has to be loaded before it can be built. `in_a_box`: only a box out of a store or with ammunition says what is in it by one word. Until it is opened
/// there is no more of that than its picture on the box.
template <class F>
void each_reference(std::string_view text, F&& f) {
    constexpr std::string_view kContents = "\"contents\":";
    constexpr std::string_view kStart = "\"extref://";
    for (size_t at = 0; (at = text.find(kStart, at)) != text.npos;) {
        const size_t begin = at + 1, end = text.find('"', begin);
        if (end == text.npos) return;
        f(text.substr(begin, end - begin), text.substr(0, at).ends_with(kContents) && !COOP_MUT("what_is_in_a_box_is_loaded"));
        at = end + 1;
    }
}

/// The object that the game moves, stores and hides for it: that of the whole group, if it is in one. A new barrel that is
/// open is still below its gun, or in one group with the sight on it.
inline g::GameObject* outermost(const Body& b) {
    g::CompoundRigidbody* joined = il2::alive(b.body) ? b.body->parent_backing().get() : nullptr;
    return il2::alive(joined) ? joined->get_gameObject() : b.object.get();
}

inline int spawned_count() {
    g::Items* items = g::Items::_instance();
    return il2::alive(items) && items->_spawnedObjects() ? items->_spawnedObjects()->size() : 0;
}

/// Of one thing in a bag: as it was written down, and which objects that are.
struct Shelved {
    Lying what;  // without its text
    std::string text;
    std::vector<Extra> extras;
    std::vector<Thing> things;
};
/// What is in a bag of which somebody has a text, by that. Taken to pieces at the first question.
struct Scribe::Shelf {
    std::string text;
    std::vector<Extra> extras;
    std::vector<std::vector<Thing>> lies;  // in the order of the text; empty again when it has been taken to pieces
    std::string rest;
    std::vector<Shelved> things;
    bool read = false;
};
/// A bag that becomes what a content says.
struct Scribe::Filling {
    Payload payload;
    BagText wants;  // points into it
    struct Fresh {
        std::vector<content::Index> items;
        std::vector<content::Prefab> prefabs;  // of these
        std::vector<ghost::glue::SmallAssets::Ref> pictures;
        bool asked = false;
    };
    std::vector<Fresh> fresh;  // for each of these
    Thing made = 0;            // it is filled for the first time, and nobody has it yet
    std::vector<Born> born;    // what has come into it so far
};

/// As long as this lives the game leaves out what only this machine knows of all that is stored in these, as it does with a box for which nobody has paid.
class LeftOut {
public:
    LeftOut(Things&, const std::vector<Body*>& holders);
    ~LeftOut();
    LeftOut(const LeftOut&) = delete;
    LeftOut& operator=(const LeftOut&) = delete;
    /// It writes an empty place for each of them, and that goes too. `state` can be null.
    void close_the_gaps(g::CompoundObjectState* state) const;

private:
    void look(Things&, const Body& holder, int depth);
    std::vector<il2::Handle<g::SerializableObjectRoot>> roots_;
};

struct Scribe::Jobs {
    static constexpr u32 kTold = 40;  // lines in the log

    struct Job {
        u32 id = 0;
        Payload payload;
        std::vector<content::Prefab> prefabs;
        std::vector<content::Index> wanted;
        std::vector<ghost::glue::SmallAssets::Ref> pictures;
        std::unique_ptr<Filling> bag;  // … is what is done: a bag that stands here is changed, or one that has just been made is filled
    };
    struct Known {
        std::unique_ptr<Works> works;
        Reading last;     // as it was when `version` was given
        Hanging hanging;
        double asked_at = -1;  // Scribe::strange(), and what it has said
        bool strange = false;
        u32 version = 0;
        std::unique_ptr<Shelf> shelf;  // of a bag
        Thing order = 0;               // it has come out of a bag of my player's: its place in the group is that which it had in the text of that, and not by its number
    };

    // One thing that cannot be written or built is no reason to stop with all the others.
    Feature feature{"items"}, texts{"items"};
    PayloadCoder coder;
    Payload fresh, before;
    std::vector<Extra> extras;
    Reading reading, asked;
    std::vector<Body*> group;
    std::vector<Job> jobs;
    std::unordered_map<Thing, Known> known;
    std::vector<Thing> unfinished;
    std::vector<Thing> elsewhere;  // Hanging::elsewhere(). Almost always empty
    std::vector<Thing> folding;    // bags that open or shut before my player's eyes
    /// What my player's hand has taken out of somebody else's bag, as that was written down.
    struct Taken {
        Shelved was;
        std::vector<Thing> things;  // of these
        bool one = false;           // off a stack
    };
    std::vector<Taken> taken;
    size_t swept_at = 64;
    u32 last_version = 0;
    u32 saved = 0, saved_same = 0, unwritten = 0, built = 0, failed = 0, slow = 0, changed = 0;
    u32 followed = 0, filled = 0, emptied = 0, others = 0;  // bags that were changed, and things that have come into them or gone

    template <class F>
    bool guarded(const char* what, F&& f) {
        if (!feature.on()) feature.set_on(true);
        return guard(feature, what, static_cast<F&&>(f));
    }
    /// What belongs to somebody else stands still here. If something about it changes all the same (and it was not the mod
    /// that has taken a part of it away), it is built again and again: so the log says what it was.
    void restless(const Body& b, const char* where) {
        if (++changed > kTold) return;
        COOP_INFO("items: somebody else's %s has changed here: %s", std::string(content::ref_id(b.def)).c_str(), where ? where : "something about it");
    }
    /// The game's own converter is only for what the scribe's does not know: it is slow enough to be seen.
    void to_text(g::CompoundObjectState* state, std::string& text) {
        if (!guard(texts, "write a text", [&] { write_text(state, text); })) {
            slow++;
            texts.set_on(true);
            text = il2::to_utf8(g::JsonConvert::SerializeObject(state));
        }
        if (content::more_than_the_game()) name_what_all_have(text);
    }
    /// The rounds out of a pack that are in it get the names of those that the others are told instead.
    static void name_what_all_have(std::string& text);
    g::CompoundObjectState* from_text(const std::string& text) {
        g::CompoundObjectState* state = nullptr;
        if (guard(texts, "read a text", [&] { state = read_text(text); })) return state;
        slow++;
        texts.set_on(true);
        return il2::cast<g::CompoundObjectState>(g::JsonConvert::DeserializeObject(text, il2::type_object<g::CompoundObjectState>()));
    }
};

/// Its scripts, looked up at the first question.
template <class Map>
auto& known_of(Map& known, size_t& swept_at, Things& things, const Body& b) {
    auto& k = known[b.number];
    if (!k.works) {
        g::VirtualRigidbody* barrel = b.barrel;
        k.works = std::make_unique<Works>(b.object, il2::alive(barrel) ? barrel->get_gameObject() : nullptr);
        if (known.size() > swept_at) {
            std::erase_if(known, [&](const auto& e) { return e.first != b.number && !things.find(e.first); });
            swept_at = 64 + 2 * known.size();
        }
    }
    return k;
}

}  // namespace coop::items
