// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/led/glue/module.hpp"

#include "game/led/led.hpp"
#include "game/schema.hpp"
#include "rep/replicator.hpp"

namespace coop::led {

namespace app = mod::app;

namespace glue {

namespace {
BlowsModule* g_module = nullptr;
}  // namespace

BlowsModule::BlowsModule() : Module("blows", {game::kItem, game::kPlayer}, {game::kCutOver}) { g_module = this; }
BlowsModule::~BlowsModule() { g_module = nullptr; }

void BlowsModule::forget() {
    hooks.clean();
    host.forget();
    guest.forget();
}

/// Also when only this feature stops: what is led goes back on its rails, and strokes count as they are told.
void BlowsModule::session_ended() {
    hooks.clean();
    host.give_back(app::frame().now);
    guest.forget();
}

void BlowsModule::update(const mod::Frame& frame) {
    hooks.clean();
    if (app::is_host() && app::in_world()) host.update(frame.now);
}

void BlowsModule::fixed(const mod::Frame& frame) {
    hooks.clean();
    if (app::is_host() && app::in_world()) host.step(frame.now);
}

void BlowsModule::late(const mod::Frame& frame) {
    if (!app::in_world()) return;
    if (app::is_host()) host.late();
    else if (app::is_client()) guest.late(frame.now);
}

void BlowsModule::streamed(rep::Entity& e, rep::FieldId field) {
    if (!app::is_host()) return;
    const double now = app::frame().now;
    if (e.kind == game::kItem && field == game::item_stream::kWish) host.streamed(e, now);
    for (const items::Hand hand : {items::kLeft, items::kRight})
        if (e.kind == game::kPlayer && field == rep::FieldId(game::player_stream::kFist + int(hand))) host.fists.streamed(e, hand, now);
}

void BlowsModule::owner_changed(rep::Entity& e, rep::PeerId before, Bytes args) {
    if (e.kind != game::kItem || !app::is_host()) return;
    // Hers, and nobody has given it to her (items: HandArgs): he who had it has left.
    const bool left = e.owner == app::self() && before != app::self() && args.empty();
    host.owner_changed(e, left ? before : rep::kNoPeer, app::frame().now);
}

void BlowsModule::despawned(rep::Entity& e) {
    if (!app::is_host()) return;
    if (e.kind == game::kItem) host.ended(e.id);
    else if (e.kind == game::kPlayer) host.fists.ended(e.owner);
}

void BlowsModule::event(rep::Entity* about, rep::EventKind kind, Bytes, rep::PeerId from, double) {
    if (kind == game::kCutOver && about && from == rep::kHost && app::is_client()) guest.is_out(about->id);
}

void BlowsModule::numbers(std::string& line) {
    if (app::is_host()) host.numbers(line);
    else line += "near somebody " + std::to_string(guest.near());
}

namespace {
/// Null: this is no host, or the feature is off.
BlowsModule* leading() { return g_module && g_module->feature.on() && app::is_host() ? g_module : nullptr; }
}  // namespace

}  // namespace glue

using glue::leading;

std::unique_ptr<mod::Module> make_module() { return std::make_unique<glue::BlowsModule>(); }

rep::PeerId whose_hand(::game::MeleeWeapon* weapon) {
    glue::BlowsModule* m = leading();
    const glue::Host::One* one = m ? m->host.led_by(weapon) : nullptr;
    return one ? one->who : rep::kNoPeer;
}

bool may_strike(::game::MeleeWeapon* weapon, ::game::Collider* touched) {
    glue::BlowsModule* m = leading();
    glue::Host::One* one = m ? m->host.led_by(weapon) : nullptr;
    return one && m->host.may_strike(*one, touched);
}

std::optional<float> speed_of_the_hand(::game::MeleeWeapon* weapon) {
    glue::BlowsModule* m = leading();
    const glue::Host::One* one = m ? m->host.led_by(weapon) : nullptr;
    const Wish* w = one ? one->lead.wish() : nullptr;
    return w && w->held ? std::optional(w->hand) : std::nullopt;
}

rep::PeerId whose_hand(::game::HandCollider* palm) {
    glue::BlowsModule* m = leading();
    const glue::Fists::One* one = m ? m->host.fists.led_by(palm) : nullptr;
    return one ? one->who : rep::kNoPeer;
}

std::optional<float> speed_of_the_hand(::game::HandCollider* palm) {
    glue::BlowsModule* m = leading();
    const glue::Fists::One* one = m ? m->host.fists.led_by(palm) : nullptr;
    const Wish* w = one ? one->lead.wish() : nullptr;
    return w ? std::optional(w->hand) : one ? std::optional(0.0f) : std::nullopt;
}

Stroke stroke(items::Hand fist, rep::EntityId enemy, rep::PeerId from, double said, double waited) {
    glue::BlowsModule* m = leading();
    return m ? m->host.stroke(fist, enemy, from, said, waited) : Stroke::Counts;
}

Stroke stroke(rep::EntityId thing, rep::EntityId enemy, rep::PeerId from, double said, double waited) {
    glue::BlowsModule* m = leading();
    return m && thing != rep::kNoEntity ? m->host.stroke(thing, enemy, from, said, waited) : Stroke::Counts;
}

}  // namespace coop::led
