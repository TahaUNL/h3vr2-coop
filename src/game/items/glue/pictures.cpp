// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/pictures.hpp"

#include "base/mutation.hpp"
#include "game/items/fields.hpp"
#include "game/items/inside.hpp"
#include "game/schema.hpp"
#include "game/stores/stores.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::items {

namespace app = mod::app;

namespace {
rep::Entity* entity(EntityId item) { return app::registry().find(item); }
PayloadCoder& coder() {
    static PayloadCoder& one = *new PayloadCoder;
    return one;
}
}  // namespace

// ---- of others

void GhostPicture::fill_from(Thing thing) {
    guard(errors_, "take a picture of a thing", [&] {
        if (Body* body = things_.find(thing)) ghost_.fill_from(body->object);
    });
}

void GhostPicture::read() {
    inside_old_ = true;
    guard(errors_, "read how a thing looks", [&] {
        if (rep::Entity* e = entity(item_)) ghost_.read(*e);
    });
}

void GhostPicture::streamed(rep::FieldId field) {
    guard(errors_, "read how a thing looks", [&] {
        if (rep::Entity* e = entity(item_)) ghost_.streamed(*e, field);
    });
}

void GhostPicture::state_changed(rep::FieldId field) {
    if (field == game::item_state::kContent) {
        inside_old_ = true;
        return;
    }
    guard(errors_, "read how a thing looks", [&] {
        if (rep::Entity* e = entity(item_)) ghost_.state_changed(*e, field);
    });
}

void GhostPicture::update(PeerId owner) {
    guard(errors_, "move the parts of a picture", [&] { ghost_.update(app::registry().playback(owner)); });
    if (inside_old_ && ghost_.opened()) guard(errors_, "look into a bag that somebody holds", [&] { look_inside(); });
}

/// The game has everything that is in a bag in its save text, also when it is closed. It is read when somebody can see it. (That is only until the bag itself stands there: an open bag of a
/// friend is the real thing, and its picture is seen for the frames in which that is built. No test looks at those.)
void GhostPicture::look_inside() {
    inside_old_ = false;
    rep::Entity* e = entity(item_);
    Content content;
    Payload payload;
    std::vector<ghost::Lies> lies;
    if (e && items::read(e->state(game::item_state::kContent), item_, content) && coder().read(content.payload, payload)) lies = what_lies_in(payload);
    ghost_.lies_in(std::move(lies), hangs(payload));
}

/// The tag of a box that nobody has paid for says what its owner would pay. My player reads what he would pay himself, as on what stands there for him (StoreBox.UpdatePriceDisplay).
void GhostPicture::price_for_me(std::string& text) {
    if (!text.starts_with('$') || COOP_MUT("the_tag_says_what_he_would_pay")) return;
    guard(errors_, "read what a box costs", [&] {
        const rep::Entity* e = entity(item_);
        Content content;
        Payload payload;
        if (!e || !items::read(e->state(game::item_state::kContent), item_, content) || !coder().read(content.payload, payload)) return;
        for (const Extra& extra : payload.extras)
            if (extra.what == What::ForSale) text = "$" + std::to_string(stores::price_here((extra.index >> 4) + 1, int(extra.value)));
    });
}

void GhostPicture::place(const Pose& world, float scale) {
    guard(errors_, "put a picture in its place", [&] { ghost_.place(world, scale); });
}
void GhostPicture::show(bool on) {
    guard(errors_, "show a picture", [&] { ghost_.show(on); });
}

// ---- of mine

void GhostLook::write(Thing thing) {
    guard(errors_, "write how a thing looks", [&] {
        if (Body* body = things_.find(thing)) writer_.write(body->object);
    });
}
void GhostLook::stop() {
    guard(errors_, "stop writing how a thing looks", [&] { writer_.stop(); });
}
void GhostLook::restart() {
    guard(errors_, "write anew how a thing looks", [&] { writer_.restart(); });
}

}  // namespace coop::items
