#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/InternalReference_1.hpp"
#include "gen/Footlong/CompoundObjectState.hpp"
#include "gen/Footlong/CompoundObjectState_ObjectState.hpp"
#include "gen/Footlong/CompoundObjectState_SavedTransform.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/ObjectSerialization.hpp"
#include "gen/Footlong/PROccludable.hpp"
#include "gen/Footlong/PROcclusionRoom.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/RoundData.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/SerializableObjectRoot_ObjectEntry.hpp"
#include "gen/Footlong/SpawnedItem.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Newtonsoft.Json/JsonConvert.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/scribe_jobs.hpp"

#include "game/applying.hpp"

namespace coop::items {

using il2::alive;

namespace {

/// How many things a save text builds, without what is stored in them: {"Objects":[{...},{...}],...
size_t things_in(std::string_view text) {
    size_t n = 0;
    int depth = 0;
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (c == '"') {
            for (i++; i < text.size() && text[i] != '"'; i++) i += text[i] == '\\';
        } else if (c == '{' || c == '[') {
            n += depth++ == 2;
        } else if ((c == '}' || c == ']') && --depth == 1) {
            break;
        }
    }
    return n;
}

/// In a level the game draws only what is in the rooms that can be seen, and each thing says by itself in which it is. Loot
/// does; what is built has nobody who would tell it to.
void show_only_in_its_room(g::GameObject* object) {
    auto* rooms = g::PROcclusionRoom::rooms().get();
    if (!rooms || rooms->size() == 0 || il2::get_component<g::PROccludable>(object) || COOP_MUT("drawn_behind_walls")) return;
    auto* shows = il2::add_component<g::PROccludable>(object);
    shows->dynamic() = true;
    shows->GetRenderersFromChildren(false);
    shows->CalculateInRooms();
}

}  // namespace

void Scribe::Jobs::name_what_all_have(std::string& text) {
    std::string told;
    size_t kept = 0;
    each_reference(text, [&](std::string_view ref, bool) {
        // {"ItemDef":"extref://...","Fired":false}: what only names a thing of the pack, a CHIP for one, names it still when it comes back.
        const size_t end = size_t(ref.data() - text.data()) + ref.size();
        if (!std::string_view(text).substr(end).starts_with("\",\"Fired\":") || content::index_of(ref) != content::kNone) return;
        const content::Index instead = content::stand_in(content::asset<g::ItemDef>(ref));
        if (instead == content::kNone) return;
        const size_t at = end - ref.size();
        told.append(text, kept, at - kept).append(content::ref_id(instead));
        kept = end;
    });
    if (kept == 0) return;
    told.append(text, kept);
    text = std::move(told);
}

Scribe::Scribe(Things& things) : things_(things), jobs_(std::make_unique<Jobs>()) {
    things_.strange = [this](const Body& b) { return strange(b); };
}
Scribe::~Scribe() {
    things_.strange = [](const Body& b) { return b.def == content::kNone; };
}

bool Scribe::strange(const Body& b) {
    if (b.def == content::kNone) return true;
    if (!content::more_than_the_game()) return false;
    Jobs& j = *jobs_;
    bool yes = false;
    j.guarded("look for what only this game has", [&] {
        Jobs::Known& k = known_of(j.known, j.swept_at, things_, b);
        // Of each one of a group, and of its leader for each of them.
        if (const double now = moment(); std::exchange(k.asked_at, now) != now) {
            j.asked.clear();
            k.works->look(j.asked, now);
            k.strange = j.asked.only_here() && !COOP_MUT("he_tells_of_rounds_that_nobody_knows");
        }
        yes = k.strange;
    });
    return yes;
}

void Scribe::clear() {
    jobs_->jobs.clear();
    jobs_->known.clear();
    jobs_->unfinished.clear();
    jobs_->elsewhere.clear();
    jobs_->folding.clear();
    jobs_->taken.clear();
}

namespace {

/// The game would write nothing about it but its definition and its seed.
bool nothing_to_save(const Body& b, bool& spent) {
    auto* round = il2::get_component<g::Round>(b.object);
    spent = round && round->roundData() && round->roundData()->fired();
    if (round) return true;
    auto* entries = b.root->Components().get();
    for (int i = 0; entries && i < entries->size(); i++)
        if ((*entries)[i] && alive((*entries)[i]->Target().get())) return false;
    return true;
}

}  // namespace

void Scribe::save(Thing thing, const Content* before, Saved& out, bool alone) {
    Jobs& j = *jobs_;
    out.same = false;
    out.identity = 0;
    out.things.clear();
    out.payload.clear();
    j.group.clear();
    things_.group(thing, j.group);
    if (alone) std::erase_if(j.group, [&](const Body* b) { return b->number != thing; });
    if (things_.more()) {
        std::vector<Body*> told;
        for (Body* b : j.group)
            if (!things_.only_here(*b)) told.push_back(b);
        j.group = std::move(told);
    }
    if (j.group.empty()) return;
    // Always in the order in which they came into being, which is the one in which building brings them out: so an
    // unchanged group gives the same text here and there, whichever of its things leads it.
    // What a friend has just taken out of my player's bag has the order of that text: so what he has in his hand has it as well.
    const auto place = [&](const Body* b) {
        const auto it = j.known.find(b->number);
        return it != j.known.end() && it->second.order ? it->second.order : b->number;
    };
    std::sort(j.group.begin(), j.group.end(), [&](const Body* a, const Body* b) { return place(a) < place(b); });
    const game::Applying applying;
    const double now = moment();
    Payload& p = j.fresh;
    const auto extras = [&](const Body& b) {
        Jobs::Known& k = known_of(j.known, j.swept_at, things_, b);
        k.works->read(u8(out.things.size()), now, p.extras);
        if (!COOP_MUT("forgets_what_it_has_told")) k.hanging.told();
    };

    const auto short_form = [&](const Body& b) {
        p.plain = true;
        p.text.clear();
        p.extras.clear();
        out.things.clear();
        p.seed = COOP_MUT("a_new_number_each_time") ? 0 : b.root->get_InstanceSeed();
        nothing_to_save(b, p.spent);
        extras(b);
        out.things.push_back(b.number);
    };
    bool spent = false;
    bool written = j.guarded("write down", [&] {
        // What it is told as is another one, and that has not the same scripts.
        if (j.group.size() == 1 && (j.group[0]->told != content::kNone || nothing_to_save(*j.group[0], spent))) return short_form(*j.group[0]);
        p.plain = false;
        p.seed = 0;
        p.spent = false;
        p.extras.clear();
        auto* roots = il2::List<g::SerializableObjectRoot*>::New();
        // Also those whose root is switched off: a box from the shop that nobody has paid for is no thing of my stash, but it
        // is one for the others.
        for (const Body* b : j.group) {
            extras(*b);
            out.things.push_back(b->number);
            roots->Add(b->root);
        }
        int part = int(j.group.size());
        for (const Body* b : j.group) read_inside(*b, part, now, p.extras);
        put_at_rest(j.group, [&] {
            const LeftOut unsaid(things_, j.group);
            g::CompoundObjectState* state = g::ObjectSerialization::SerializeObjectsInternal(j.group[0]->object, roots);
            if (!state) il2::fail("the game does not write it down");
            unsaid.close_the_gaps(state);
            j.to_text(state, p.text);
        });
        if (j.group.size() == 1 && known_of(j.known, j.swept_at, things_, *j.group[0]).works->bag()) in_the_same_words(*j.group[0], p);
    });
    written = written && j.coder.write(p, out.payload);
    if (written && !p.plain && j.group.size() == 1)
        j.guarded("remember what is in a bag", [&] {
            if (known_of(j.known, j.swept_at, things_, *j.group[0]).works->bag()) note_shelf(*j.group[0], p.text, p.extras);
        });
    const bool known = before && !before->payload.empty() && j.coder.read(before->payload, j.before);
    if (!written) {
        j.unwritten++;
        // Then what the others know already is better than less, if it is as many things.
        const size_t parts = !known ? 0 : j.before.plain ? 1 : things_in(j.before.text);
        if (known && parts == j.group.size() && !COOP_MUT("forgets_what_is_known")) {
            out.things.clear();
            for (const Body* b : j.group) out.things.push_back(b->number);
            out.identity = before->identity;
            out.payload.assign(before->payload.begin(), before->payload.end());
            out.same = true;
            return;
        }
        // There is something in it that cannot be told. Then at least that there is one.
        const Body* leader = things_.find(thing);
        if (!leader || !j.guarded("write down the rest", [&] { short_form(*leader); }) || !j.coder.write(p, out.payload)) {
            p = {};
            p.plain = true;
            out.payload.clear();
            out.things = {thing};
            j.coder.write(p, out.payload);
        }
    }
    j.saved++;
    out.identity = identity_of(p);
    out.same = known && same_state(j.before, p);
    j.saved_same += out.same;
}

bool Scribe::busy() {
    return (content::scene_is_loading() && !COOP_MUT("builds_into_the_wrong_scene")) || g::ObjectSerialization::get_IsSerializing() || g::ObjectSerialization::get_IsDeserializing();
}

/// What came out before something went wrong.
void Scribe::clear_away(int first_new, const std::vector<Body*>& bodies) {
    Jobs& j = *jobs_;
    j.guarded("clear away", [&] {
        g::Items* items = g::Items::_instance();
        auto* all = alive(items) ? items->_spawnedObjects().get() : nullptr;
        for (int i = first_new; all && i < all->size() && !COOP_MUT("leaves_the_rest_lying"); i++) {
            g::GameObject* left = (*all)[i].Instance_backing;
            if (!alive(left)) continue;
            g::VirtualRigidbody* barrel = Things::barrel_of(left);
            for (g::GameObject* object : {barrel ? barrel->get_gameObject() : nullptr, left}) {
                if (!object) continue;
                il2::fast::set_active(object, false);
                il2::destroy(object);
            }
        }
    });
    for (Body* b : bodies) things_.forget(b->number);
    things_.made.clear();
}

Progress Scribe::build(u32 id, const BuildOrder& order, std::vector<Thing>& out, const Destroy& destroy) {
    Jobs& j = *jobs_;
    out.clear();
    auto at = std::find_if(j.jobs.begin(), j.jobs.end(), [&](const Jobs::Job& job) { return job.id == id; });
    if (at == j.jobs.end()) {
        Jobs::Job job;
        job.id = id;
        bool readable = order.payload.empty() || j.coder.read(order.payload, job.payload);
        if (order.payload.empty() || order.plain || !readable || job.payload.plain) job.wanted.push_back(order.def);
        if (!readable && !order.plain) {
            COOP_WARN("items: the content of a thing (definition %u) cannot be read", unsigned(order.def));
            j.failed++;
            return Progress::Failed;
        }
        if (BagText pieces; !order.plain && !order.copy && !order.at_once && !job.payload.plain && !COOP_MUT("bags_are_filled_at_once") && objects_in(job.payload.text) > 1 &&
                            take_to_pieces(job.payload.text, pieces) && !pieces.things.empty() && objects_in(pieces.rest) == 1) {
            // All of it in one frame is some 27 million instructions for a full backpack.
            job.bag = std::make_unique<Filling>();
            job.bag->payload = job.payload;
            take_to_pieces(job.bag->payload.text, job.bag->wants);
            job.payload.text = job.bag->wants.rest;
            std::erase_if(job.payload.extras, [](const Extra& e) { return e.part != 0; });
        }
        if (!order.plain && !job.payload.plain)
            each_reference(job.payload.text, [&](std::string_view ref, bool in_a_box) {
                const content::Index i = content::index_of(ref);
                if (g::ItemDef* def = in_a_box ? content::item(i) : nullptr) return job.pictures.push_back(ghost::glue::small_assets().get(def->_icon().get()));
                if (i != content::kNone && std::find(job.wanted.begin(), job.wanted.end(), i) == job.wanted.end()) job.wanted.push_back(i);
            });
        for (content::Index i : job.wanted) job.prefabs.emplace_back(i);
        j.jobs.push_back(std::move(job));
        at = j.jobs.end() - 1;
    }
    if (at->bag && at->bag->made) return fill(id, order, out, destroy);
    if (busy()) return Progress::Working;
    for (const content::Prefab& p : at->prefabs)
        if (!p.ready() && !p.failed() && !order.at_once) return Progress::Working;
    for (const auto& p : at->pictures)
        if (p.busy() && !order.at_once) return Progress::Working;

    Jobs::Job job = std::move(*at);
    j.jobs.erase(at);
    const Payload& p = job.payload;
    const bool plain = order.plain || order.payload.empty() || p.plain;
    const int first_new = spawned_count();
    // The game reports each part that it attaches or stores again, and a box that is paid for as bought.
    const game::Applying applying(COOP_MUT("my_player_did_it") ? game::Applying::Credit::LocalPlayer : game::Applying::Credit::Nobody);
    things_.made.clear();
    things_.building = true;
    std::vector<Body*> bodies;
    const bool good = j.guarded("build", [&] {
        if (plain) {
            g::ItemDef* def = content::item(order.def);
            if (!def) il2::fail("there is no definition %u", unsigned(order.def));
            g::GameObject* object = g::Items::SpawnItem(def, order.pose.p, order.pose.q);
            if (!object) il2::fail("the game has made nothing");
            Body& b = things_.add(object);
            bodies.push_back(&b);
            if (!order.plain && !order.payload.empty()) {
                b.root->_instanceSeed() = p.seed;
                if (auto* round = il2::get_component<g::Round>(object); round && p.spent) {
                    round->roundData()->fired() = true;
                    round->UpdateDisplay();
                }
            }
        } else {
            g::CompoundObjectState* state = j.from_text(p.text);
            if (!state || !state->Objects() || state->Objects()->size() == 0) il2::fail("there is nothing in it");
            // The pose is that of the thing that leads the item, and the text is relative to the first.
            Pose root = order.pose;
            if (order.leads > 0 && order.leads < state->Objects()->size() && !COOP_MUT("the_first_one_leads")) {
                const g::CompoundObjectState_SavedTransform& t = (*state->Objects())[order.leads]->Transform();
                root = root * inverse(Pose{t.Position, t.Rotation});
            }
            il2::Array<g::GameObject*>* objects = g::ObjectSerialization::RestoreObjects(state, root.p, root.q);
            for (int i = 0; i < objects->size(); i++) {
                if (!alive((*objects)[i].get())) il2::fail("the game has not made part %d of %d", i, objects->size());
                bodies.push_back(&things_.add((*objects)[i]));
            }
        }
        for (size_t i = 0; i < bodies.size(); i++) {
            Works& works = *known_of(j.known, j.swept_at, things_, *bodies[i]).works;
            std::vector<Extra>& mine = j.extras;
            mine.clear();
            if (!order.plain)
                for (const Extra& e : p.extras)
                    if (e.part == i || COOP_MUT("extras_for_everybody")) mine.push_back(e);
            works.settle(mine);
            works.write(mine);
        }
        // They hear of being joined to others only from their first Start() on.
        for (const Body* b : bodies)
            if (auto* t = il2::get_component<g::Throwable>(b->object); t && alive(b->body) && !COOP_MUT("nobody_hears_of_it")) t->_parentBody() = b->body->parent_backing();
        if (!order.plain) {
            for (g::GameObject* object : things_.made)
                if (alive(object) && il2::get_component<g::SerializableObjectRoot>(object)) things_.add(object);
            write_inside(bodies, p.extras);
        }
    });
    things_.building = false;

    if (!good) {
        j.failed++;
        clear_away(first_new, bodies);
        return Progress::Failed;
    }
    // Before they are parked, for only what is awake is looked at. Not what is stored in them: that is switched off, and
    // the game shows a picture of it.
    j.guarded("show it in its room", [&] {
        for (const Body* b : bodies) show_only_in_its_room(b->object);
    });
    j.guarded("park", [&] {
        // One of its own gets a number of its own as soon as somebody asks for it: a machine pays by that.
        if (order.copy && !COOP_MUT("copies_share_a_number"))
            for (g::GameObject* object : things_.made)
                if (auto* root = alive(object) ? il2::get_component<g::SerializableObjectRoot>(object) : nullptr) root->_instanceSeed() = 0;
        // What is stored in it are things of their own.
        for (g::GameObject* object : things_.made) {
            if (!alive(object) || std::any_of(bodies.begin(), bodies.end(), [&](const Body* b) { return b->object == object; })) continue;
            if (!il2::get_component<g::SerializableObjectRoot>(object) || COOP_MUT("forgets_what_is_inside")) continue;
            const Body& b = things_.add(object);
            things_.born.push_back({b.number, b.def, Origin::Play, 0, 0});
        }
        for (const Body* b : bodies)
            if (!COOP_MUT("stands_there_at_once")) il2::fast::set_active(outermost(*b), false);
    });
    things_.made.clear();
    if (!plain && bodies.size() == 1)
        j.guarded("remember what is in a bag", [&] {
            if (known_of(j.known, j.swept_at, things_, *bodies[0]).works->bag()) note_shelf(*bodies[0], p.text, p.extras);
        });
    if (job.bag) {
        job.bag->made = bodies[0]->number;
        j.jobs.push_back(std::move(job));
        return Progress::More;
    }
    for (const Body* b : bodies) {
        out.push_back(b->number);
        j.unfinished.push_back(b->number);
    }
    j.built++;
    return Progress::Done;
}

void Scribe::cancel(u32 id, const Destroy& destroy) {
    Thing half = 0;
    for (const Jobs::Job& job : jobs_->jobs)
        if (job.id == id && job.bag) half = job.bag->made;
    std::erase_if(jobs_->jobs, [&](const Jobs::Job& job) { return job.id == id; });
    if (half && !COOP_MUT("half_filled_bags_stay")) destroy(half);
}

u32 Scribe::mark(Thing thing) {
    Jobs& j = *jobs_;
    j.group.clear();
    things_.group(thing, j.group);
    u32 sum = 0;
    const double now = moment();
    for (const Body* b : j.group) {
        j.guarded("look", [&] {
            Jobs::Known& k = known_of(j.known, j.swept_at, things_, *b);
            const bool his = k.works->foreign();
            const char* where = nullptr;
            j.reading.clear(his);
            k.works->look(j.reading, now);
            const bool other = j.reading.replaces(k.last, &where);
            if (his && other && k.version != 0) j.restless(*b, where);
            // On somebody else's it hangs here as it likes, and that is no reason to build it anew.
            const bool news = (!his || COOP_MUT("swings_on_everybodys")) && k.hanging.news(j.reading.hangs(), now);
            std::erase(j.elsewhere, b->number);
            if (!his && k.hanging.elsewhere()) j.elsewhere.push_back(b->number);
            if (other || news || k.version == 0) k.version = ++j.last_version;
            // The same whoever leads the group.
            sum += k.version * 2654435761u;
        });
    }
    return sum;
}

bool Scribe::at_rest(Thing thing) {
    Jobs& j = *jobs_;
    j.group.clear();
    things_.group(thing, j.group);
    bool rests = true;
    for (const Body* b : j.group) j.guarded("rest", [&] { rests = rests && known_of(j.known, j.swept_at, things_, *b).works->at_rest(); });
    return rests;
}

bool Scribe::hangs(Thing thing) {
    Jobs& j = *jobs_;
    const Body* b = things_.find(thing);
    bool yes = false;
    if (b) j.guarded("look at a bag", [&] { yes = known_of(j.known, j.swept_at, things_, *b).works->hangs(); });
    return yes;
}

rep::PeerId Scribe::thrown_by(Thing thing) {
    Jobs& j = *jobs_;
    const Body* b = things_.find(thing);
    rep::PeerId who = rep::kNoPeer;
    if (b) j.guarded("ask whose a grenade is", [&] { who = known_of(j.known, j.swept_at, things_, *b).works->thrown_by(); });
    return who;
}

bool Scribe::may_swing(Thing thing) {
    Jobs& j = *jobs_;
    std::erase_if(j.elsewhere, [&](Thing t) { return !things_.find(t); });
    if (j.elsewhere.empty()) return false;
    j.group.clear();
    things_.group(thing, j.group);
    return std::any_of(j.group.begin(), j.group.end(), [&](const Body* b) { return std::find(j.elsewhere.begin(), j.elsewhere.end(), b->number) != j.elsewhere.end(); });
}

void Scribe::arm(Thing thing, bool mine) {
    Jobs& j = *jobs_;
    j.group.clear();
    things_.group(thing, j.group);
    for (const Body* b : j.group) {
        j.guarded("arm", [&] { known_of(j.known, j.swept_at, things_, *b).works->arm(mine, moment()); });
        if (std::find(j.unfinished.begin(), j.unfinished.end(), b->number) == j.unfinished.end()) j.unfinished.push_back(b->number);
    }
}

void Scribe::late() {
    Jobs& j = *jobs_;
    fold();
    if (j.unfinished.empty()) return;
    const double now = moment();
    std::erase_if(j.unfinished, [&](Thing t) {
        const Body* b = things_.find(t);
        bool done = true;
        if (b) j.guarded("finish", [&] { done = known_of(j.known, j.swept_at, things_, *b).works->finish(now); });
        return done;
    });
}

void Scribe::warm_up() {
    jobs_->guarded("warm up", learn_texts);
}

void Scribe::numbers(std::string& line) const {
    const Jobs& j = *jobs_;
    line += "written down " + std::to_string(j.saved) + " (unchanged " + std::to_string(j.saved_same) + ", not possible " + std::to_string(j.unwritten) + "), built " + std::to_string(j.built) + ", failed " + std::to_string(j.failed) + ", with the game's converter " + std::to_string(j.slow);
    if (j.followed > 0) line += ", bags changed " + std::to_string(j.followed) + " (" + std::to_string(j.filled) + " things in, " + std::to_string(j.emptied) + " out)";
    if (j.others > 0) line += ", other things given out of a bag than were seen in it " + std::to_string(j.others);
    if (j.changed > 0) line += ", changed by themselves " + std::to_string(j.changed);
}

const char* Scribe::last_error() const { return jobs_->feature.last_error; }

}  // namespace coop::items
