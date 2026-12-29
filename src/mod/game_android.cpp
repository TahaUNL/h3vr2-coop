#if defined(__ANDROID__) && defined(__aarch64__)  // in the game; tests/mod/bionic.ps1 is Android on a PC

#include "mod/game_android.hpp"

#include <elf.h>
#include <link.h>

#include <cstdio>
#include <cstring>
#include <string_view>

#include "base/log.hpp"
#include "gen/Footlong/LaserRaycasts.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/SaveManager.hpp"
#include "gen/Footlong/UpdateManager.hpp"
#include "gen/Unity.Entities/RuntimeApplication.hpp"
#include "gen/UnityEngine.CoreModule/Application.hpp"
#include "gen/UnityEngine.CoreModule/SceneManager.hpp"
#include "il2/il2.hpp"
#include "mod/clock.hpp"
#include "mod/mod.hpp"
#include "mod/version.hpp"

namespace coop::mod::game_side {

namespace {

Feature g_start = always_awake("mod");
Feature g_frame = always_awake("mod");  // of its own, so that a failed start does not count against the frames

// ---- libraries

struct Search {
    const char* library;
    std::string id;
};

int read_build_id(dl_phdr_info* info, size_t, void* into) {
    auto& search = *static_cast<Search*>(into);
    if (search.library) {
        if (!info->dlpi_name || !std::string_view(info->dlpi_name).ends_with(search.library)) return 0;
    } else {
        const auto own = reinterpret_cast<uintptr_t>(&read_build_id);
        bool ours = false;
        for (int i = 0; i < info->dlpi_phnum; i++) {
            const ElfW(Phdr)& p = info->dlpi_phdr[i];
            ours |= p.p_type == PT_LOAD && own - (info->dlpi_addr + p.p_vaddr) < p.p_memsz;
        }
        if (!ours) return 0;
    }
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)& p = info->dlpi_phdr[i];
        if (p.p_type != PT_NOTE) continue;
        const auto* at = reinterpret_cast<const u8*>(info->dlpi_addr + p.p_vaddr);
        const u8* const end = at + p.p_memsz;
        while (at + sizeof(ElfW(Nhdr)) <= end) {
            ElfW(Nhdr) note;
            std::memcpy(&note, at, sizeof note);
            const u8* name = at + sizeof note;
            const u8* content = name + ((note.n_namesz + 3) & ~3u);
            at = content + ((note.n_descsz + 3) & ~3u);
            if (note.n_type != NT_GNU_BUILD_ID || note.n_namesz != 4 || std::memcmp(name, "GNU", 4) != 0) continue;
            char hex[3];
            for (u32 k = 0; k < note.n_descsz && k < 8; k++) {
                std::snprintf(hex, sizeof hex, "%02x", content[k]);
                search.id += hex;
            }
            return 1;
        }
    }
    return 1;
}

// ---- the frame

Mod* g_mod = nullptr;

/// Whether the game really calls the mod where it should is written into the log once.
struct Calls {
    enum Point { kStart, kPhysics, kEnd };
    static constexpr double kWatched = 5;  // seconds
    int of[3] = {};
    double since = 0;
    bool told = false;

    void count(Point point) {
        if (told) return;
        of[point]++;
        const double now = seconds();
        if (since == 0) since = now;
        if (now - since < kWatched) return;
        told = true;
        COOP_INFO("frame: in %.0f s %d starts, %d physics steps, %d ends", now - since, of[kStart], of[kPhysics], of[kEnd]);
        if (of[kStart] == 0) COOP_WARN("frame: its start never comes, the end does all the work");
        if (of[kEnd] == 0) COOP_WARN("frame: its end never comes, the start does all the work, a frame late");
        if (of[kPhysics] == 0) COOP_WARN("frame: the physics steps never come");
    }
} g_calls;

template <class F>
bool attach(const char* what, F&& f) {
    return guard(g_start, what, f);
}

}  // namespace

std::string build_id(const char* library) {
    Search search{library, {}};
    dl_iterate_phdr(read_build_id, &search);
    return search.id.empty() ? "unknown" : search.id;
}

bool connect() {
    return guard(g_start, "connecting with the game", [] {
        il2::init();
        const double begin = seconds();
        il2::resolve_all();
        const std::string missing = il2::fast::resolve_all();
        if (!missing.empty()) COOP_WARN("il2: engine functions that are missing: %s", missing.c_str());
        COOP_INFO("il2: looked up in %.0f ms", (seconds() - begin) * 1e3);
    });
}

std::string version() {
    std::string text;
    guard(g_start, "version of the game", [&] { text = il2::to_utf8(game::Application::get_version()); });
    return text.empty() ? kNoVersion : text;
}

int profile() { return ::game::SaveManager::_currentProfileIndex(); }

u64 player() {
    // Not Player::I(): it would search the scene, and if it is asked too early it remembers "none" for good.
    static auto& seen = *new il2::Handle<game::Player>;  // keeps the address from being used again
    static u64 number = 0;
    game::Player* const now = game::Player::_instance();
    if (!il2::alive(now)) {
        seen.reset();
        return 0;
    }
    if (now != seen.get()) {
        seen = now;
        number++;
    }
    return number;
}

void begin_frames(Mod& mod) {
    g_mod = &mod;
    // Subscriptions are never given back; a destructor at the end of the process would call into the game.
    static il2::Subscription* kept[3];

    const bool start = attach("start of the frame", [] {
        kept[0] = new il2::Subscription(il2::listen(g_frame, "start of the frame", &game::RuntimeApplication::add_PreFrameUpdate, &game::RuntimeApplication::remove_PreFrameUpdate, [] {
            g_calls.count(Calls::kStart);
            g_mod->frame_start();
        }));
    });
    attach("physics steps", [] {
        il2::Hook<game::UpdateManager::M::RunFixedUpdates>::before(g_frame, [] {
            g_calls.count(Calls::kPhysics);
            g_mod->physics_step();
        }, il2::Order::First);
    });
    // Before the original: what throws in there would take everything behind it along.
    auto at_the_end = [] {
        g_calls.count(Calls::kEnd);
        g_mod->frame_end();
    };
    const bool end = attach("end of the frame", [&] { il2::Hook<game::LaserRaycasts::M::Complete>::before(g_frame, at_the_end, il2::Order::First); }) ||
                     attach("end of the frame, before drawing", [&] {
                         kept[1] = new il2::Subscription(il2::listen(g_frame, "end of the frame", &game::Application::add_onBeforeRender, &game::Application::remove_onBeforeRender, at_the_end));
                         COOP_WARN("frame: its end comes just before drawing");
                     });
    attach("scene unloaded", [] {
        kept[2] = new il2::Subscription(il2::listen(g_frame, "scene unloaded", &game::SceneManager::add_sceneUnloaded, &game::SceneManager::remove_sceneUnloaded, [](game::Scene) { g_mod->scene_unloaded(); }));
    });
    // In the start screen, where the mod can be asleep. What it has noted about that player must not wait for the next one in his place.
    attach("profiles that are deleted", [] {
        il2::Hook<::game::SaveManager::M::DeleteProfile>::after(g_frame, [](i32& profile, bool ran) {
            if (ran) g_mod->forget_profile(profile);
        });
    });
    if (!start && !end) COOP_ERROR("frame: the game calls the mod nowhere, it can do nothing");
}

}  // namespace coop::mod::game_side

#endif
