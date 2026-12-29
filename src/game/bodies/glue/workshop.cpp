// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/workshop.hpp"

#include "game/bodies/glue/safe.hpp"

namespace coop::bodies::glue {

::game::GameObject* Own::live() const { return object_.live(); }

void Own::go() noexcept {
    try_to("take an object away", [&] { il2::destroy_now(object_.live()); });
    object_.reset();
}

::game::GameObject* new_object(const char* name) { return ::game::GameObject::New(name); }

::game::Transform* Workshop::bench() {
    if (!bench_.live()) {
        object_ = new_object("coop bodies: workshop");
        object_->SetActive(false);
        bench_ = object_->get_transform();
    }
    return bench_;
}

::game::GameObject* Workshop::copy(::game::GameObject* original) {
    if (!il2::alive(original)) throw il2::Error(il2::Error::Kind::NullObject, "a copy of nothing was asked for");
    ::game::GameObject* made = il2::instantiate(original, bench());
    if (!il2::alive(made)) il2::fail("%s cannot be copied", il2::name_of(original).c_str());
    return made;
}

void Workshop::let_out(::game::GameObject* copy) {
    il2::fast::set_parent(copy->get_transform(), nullptr, false);
    if (!il2::fast::active_self(copy)) il2::fast::set_active(copy, true);
}

void Workshop::close() {
    bench_.reset();
    object_ = {};
}

}  // namespace coop::bodies::glue
