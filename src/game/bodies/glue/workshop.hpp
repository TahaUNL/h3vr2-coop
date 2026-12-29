// Objects of ours in the scene, and where copies of the game's objects are taken apart before they wake up.
#pragma once

#include <utility>

#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Transform;
}  // namespace game

namespace coop::bodies::glue {

/// An object of ours: it leaves the scene with this, at once.
class Own {
public:
    Own() = default;
    Own(::game::GameObject* object) : object_(object) {}
    Own(Own&&) noexcept = default;
    Own& operator=(Own&& other) noexcept {
        if (this != &other) {
            go();
            object_ = std::move(other.object_);
        }
        return *this;
    }
    ~Own() { go(); }

    /// Null when the scene has gone and has taken it along.
    ::game::GameObject* live() const;
    operator ::game::GameObject*() const { return object_; }
    ::game::GameObject* operator->() const { return object_; }

private:
    void go() noexcept;
    il2::Handle<::game::GameObject> object_;
};

/// A new, empty one.
::game::GameObject* new_object(const char* name);

/// An object of ours that is not active. What is copied under it sleeps: none of its scripts has run, and none of those
/// that are destroyed there ever will. It wakes up when it is let out.
class Workshop {
public:
    /// A copy that sleeps.
    ::game::GameObject* copy(::game::GameObject* original);
    /// Out into the scene, where it stands by itself: its Awake runs inside this call.
    static void let_out(::game::GameObject* copy);
    /// The scene goes, and everything with it.
    void close();

private:
    ::game::Transform* bench();
    Own object_;
    il2::Handle<::game::Transform> bench_;
};

}  // namespace coop::bodies::glue
