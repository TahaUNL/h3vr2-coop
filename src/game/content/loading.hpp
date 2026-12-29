// One asset out of the game's bundles, through the game's own loader: in the background, counted by it like everybody
// else's, and given back once.
//
// The loader has two weak places when something is loaded in the background and wanted at the same time by somebody who
// cannot wait. A second request counts the bundle twice, so it stays in memory for good; that is avoided here by
// waiting for the first one, but when the game comes second it happens all the same. And a bundle whose request still
// waits for others that it needs is loaded a second time, if the engine tells that request a frame later that they are
// there; that fails, and the loader forgets the bundle it had: nothing in it can be loaded any more. For that one
// keep_bundles() is there.
//
// While the game changes the scene nothing is begun here and nothing is finished by force. The new scene stands at the
// head of the engine's queue until the game lets it in, so whoever insists on something behind it would wait for ever.
#pragma once

#include "base/types.hpp"
#include "il2/runtime.hpp"

namespace coop {
struct Feature;
}
namespace game {
struct InternalReference;
struct UnityObject;
template <class T>
struct IContentLoadRequest_1;
template <class T>
struct ObjectHandle;
}  // namespace game

namespace coop::content {

class Loading {
public:
    enum class State : u8 { None, Waiting, Loading, Ready, Failed };

    Loading() = default;
    /// Null and empty references: None.
    explicit Loading(::game::InternalReference* what);
    /// Gives it back when it is Ready. One that is still Loading must not end: there is no way to stop it, and what
    /// arrives has to be given back.
    ~Loading() { release(); }
    Loading(Loading&& other) noexcept { *this = std::move(other); }
    Loading& operator=(Loading&& other) noexcept;

    /// Once per frame until it is Ready or Failed. `insist`: finish it now, also if the game stands still for it.
    /// Counts for nothing while the scene changes.
    State step(bool insist = false);
    State state() const { return state_; }
    bool busy() const { return state_ == State::Waiting || state_ == State::Loading; }
    /// Null unless it is Ready.
    ::game::UnityObject* get() const;
    void release() noexcept;

private:
    void start(bool insist);
    void finish();

    State state_ = State::None;
    il2::Handle<::game::InternalReference> what_;
    il2::Handle<::game::IContentLoadRequest_1<::game::UnityObject*>> request_;
    il2::Handle<::game::ObjectHandle<::game::UnityObject*>> handle_;
};

/// The game is on its way from one scene to another.
bool scene_is_loading();

/// Once, at the start.
void keep_bundles(Feature&);

}  // namespace coop::content
