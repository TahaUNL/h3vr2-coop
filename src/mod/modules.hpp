// The features of the mod in their fixed order. Everything the mod tells a feature goes through here:
// inside the guard of the feature, with its time measured, and only while it is switched on. It is also
// the listener of the replicator and hands on to every feature what it has named.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::mod {

class WorkQueue;

/// Why a feature does not run.
enum class Off : u8 {
    No,            // it runs
    Setting,       // named under "off" in coop.cfg
    Crashed,       // it was at work when the game crashed; off this time, on again at the next start
    CrashedAgain,  // twice in a row: off until the player switches it on
    Unfit,         // install() has failed: this version of the game lacks what it needs. Only a new start can help
    Errors,        // too many within a short time
};
/// For the player: "crashed the game".
const char* reason(Off off);

class Modules final : public rep::Listener {
public:
    explicit Modules(WorkQueue& queue) : queue_(queue) {}
    ~Modules() { g_bolt.shut = false; }

    /// The number of the feature at work is noted down there, for the case that the program never comes back
    /// from it (journal.hpp).
    void note_work_in(volatile u32* where) { at_work_ = where; }
    void set_number(size_t index, u32 number) { slots_[index].number = number; }

    /// At the start of the mod, in the order in which everything is told to them.
    template <class T, class... A>
    T& add(A&&... args) {
        auto module = std::make_unique<T>(std::forward<A>(args)...);
        T& reference = *module;
        insert(std::move(module), &app::kTypeTag<T>);
        return reference;
    }
    void add(std::unique_ptr<Module> module) { insert(std::move(module), nullptr); }

    struct State {
        const char* name = "";
        Off off = Off::No;
        const char* last_error = "";
        bool can_return = true;  // before the next start
        bool crashed = false;    // it has crashed the last run, and is on all the same
    };
    size_t count() const { return slots_.size(); }
    State state(size_t index) const;
    /// count() when there is no such feature.
    size_t index_of(std::string_view name) const;
    /// Names are compared without regard to case. False: there is no such feature.
    bool switch_off(std::string_view name, Off why);
    void note_crash(size_t index) { slots_[index].crashed = true; }
    /// The player wants it back. It is told everything it has missed at the start of the next frame. False:
    /// not possible before the next start.
    bool switch_on(std::string_view name);

    // ---- life
    void install();
    /// `registry` can be read until session_ended() has returned.
    void session_started(app::Role role, rep::Replicator& registry);
    /// Of all features that are on; a failure counts as a yes.
    bool ready_to_leave();
    void session_ended();
    void scene_ready();
    void scene_leaving();

    // ---- asleep (docs/ARCHITECTURE.md, "Alone")
    /// Every feature that would have to stop says that it can.
    bool can_rest(bool between);
    /// They give back what belongs to the scene, and then the bolt is shut. What outlives a scene goes in the next frames.
    void sleep();
    /// The bolt is open, and they are told what a feature is told that is switched on in the middle of a game.
    void wake();
    bool asleep() const { return g_bolt.shut; }

    // ---- frame
    /// First in every frame: takes leave of features that were switched off since the last one, and brings
    /// those up to date that were switched on. Whoever sleeps gives back what is left, and looks at a new scene.
    void look_after(const Frame& frame = {});
    void update(const Frame& frame);
    void fixed(const Frame& frame);
    void late(const Frame& frame);

    /// Runs something in the guard of this feature and on its account, if it is on. False: it is off, or it
    /// has failed.
    bool run(const Module& module, const char* what, const std::function<void()>& f);
    /// The same for a question to the feature of this name, which is answered asleep too: `f` may only read then. One that
    /// this mod does not have cannot answer for itself: then `f` runs without a guard of its own.
    bool ask(std::string_view name, const char* what, const std::function<void()>& f);

    /// One line per feature that has something to say about the time since the last call.
    std::vector<std::string> numbers(bool brief = false);

    /// Of all features.
    std::vector<rep::KindRules> rules() const;
    Feature& feature(size_t index) { return slots_[index].module->feature; }

    // ---- asked through app::
    Module* find(const void* tag) const;
    bool works(std::string_view name) const;
    bool scene_stands() const { return scene_; }
    bool pose_of(rep::EntityId id, int part, Pose& out);
    bool identify(::game::Collider* collider, Identity& out);
    app::Role role() const { return role_; }
    rep::Replicator* registry() const { return registry_; }

    // ---- rep::Listener
    void world_opened() override;
    void resynced() override;
    void spawned(rep::Entity& e) override;
    void despawned(rep::Entity& e) override;
    void owner_changed(rep::Entity& e, rep::PeerId before, Bytes args) override;
    void state_changed(rep::Entity& e, rep::FieldId field) override;
    void streamed(rep::Entity& e, rep::FieldId field) override;
    void refused(std::span<rep::Entity* const> group, Bytes args) override;
    void event(rep::Entity* about, rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) override;
    void peer_joined(rep::PeerId id) override;
    void peer_left(rep::PeerId id) override;
    void peer_silent(rep::PeerId id, bool silent) override;
    bool approve(rep::PeerId who, std::span<rep::Entity* const> group, Bytes args) override;
    float priority(const rep::Entity& e, rep::PeerId receiver) override;

private:
    struct Slot {
        std::unique_ptr<Module> module;
        const void* tag = nullptr;
        u64 kinds = 0;  // a bit for each
        u32 number = 0;  // see note_work_in()
        Off off = Off::No;
        bool crashed = false;
        enum class Install : u8 { Open, Done, Failed } install = Install::Open;
        // What it has been told, and not yet taken back.
        bool session = false, world = false, scene = false;
        bool anew = false;  // was switched off and on again: starts from the beginning
        // Asleep: it still has something to give back, and has not yet seen enough of this scene.
        bool restless = false, watches = false;
        // Seconds it has used.
        double in_frame = 0, sum = 0, most = 0;
        double next_report = 0;
        u32 errors_told = 0;
        std::string numbers_told;
        bool on() const { return module->feature.on(); }
        bool switched_on() const { return module->feature.state == Feature::State::On; }
        bool sleeps() const { return g_bolt.shut && !module->feature.awake_always; }
    };

    void insert(std::unique_ptr<Module> module, const void* tag);
    void bring(Slot& slot);
    void doze(const Frame& frame);
    template <class F>
    bool call(Slot& slot, const char* what, F&& f);
    template <class F>
    void clean(Slot& slot, const char* what, F&& f);
    template <class F>
    void for_kind(rep::Kind kind, const char* what, F&& f);
    template <class F>
    void for_session(const char* what, F&& f);
    static bool names(const Slot& slot, std::span<rep::Entity* const> group);

    WorkQueue& queue_;
    std::vector<Slot> slots_;
    app::Role role_ = app::Role::None;
    rep::Replicator* registry_ = nullptr;
    bool world_ = false, scene_ = false;
    bool black_ = false;
    u64 frames_ = 0;  // since the last numbers()
    volatile u32* at_work_ = nullptr;
};

}  // namespace coop::mod
