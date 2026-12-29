// What the mod loader (Scotland2) calls: setup() names the mod, late_load() starts it on Unity's thread
// when the game's code is ready, unload() comes on another thread when the game is about to end.
#if defined(__ANDROID__) && defined(__aarch64__)  // in the game; tests/mod/bionic.ps1 is Android on a PC

#include <android/log.h>
#include <dlfcn.h>
#include <unistd.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "base/log.hpp"
#include "il2/guard.hpp"
#include "il2/hook.hpp"
#include "mod/features_android.hpp"
#include "mod/files.hpp"
#include "mod/game.hpp"
#include "mod/game_android.hpp"
#include "mod/headset_android.hpp"
#include "mod/mod.hpp"
#include "mod/save_back.hpp"
#include "mod/scores_android.hpp"
#include "mod/version.hpp"
#include "net/socket.hpp"

namespace {

using namespace coop;
using namespace coop::mod;

constexpr const char* kTag = "h3vr2-coop";
constexpr const char* kGame = "com.rustltd.h3vr2";

struct ModInfo {
    const char* id;
    const char* version;
    std::uint64_t version_long;
};

/// The mod lives as long as the process: unload() can come while a frame still runs.
Mod* g_mod = nullptr;
Feature g_start = always_awake("mod");
SaveBack g_save;

/// Lines longer than about 1000 bytes are cut by Android. While the mod has its file only what is wrong stands there as well: its room is small, and what the game and
/// Android say about a crash is more use to whoever looks for a fault. Without a file, and until there is one, all of it.
void to_android(log::Level level, const char* line) {
    if (level < log::Level::Warn && g_mod != nullptr && g_mod->has_its_own_log()) return;
    constexpr int priorities[] = {ANDROID_LOG_DEBUG, ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR};
    constexpr size_t kPiece = 800;
    std::string_view rest = line;
    do {
        const std::string piece(rest.substr(0, kPiece));
        __android_log_write(priorities[int(level)], kTag, piece.c_str());
        rest.remove_prefix(piece.size());
    } while (!rest.empty());
}

/// The loader closes the library as soon as unload() has returned, while the game goes on for a moment: it
/// saves, and it destroys every object, through hooks that lead into this library. So one more reference to it
/// is taken here, and never given back.
void stay_loaded() {
    Dl_info here{};
    if (dladdr(reinterpret_cast<const void*>(&to_android), &here) == 0 || here.dli_fname == nullptr || dlopen(here.dli_fname, RTLD_NOW | RTLD_NOLOAD) == nullptr)
        COOP_WARN("the library may go before the game does: %s", dlerror());
}

Folders folders() {
    const std::string user = std::to_string(getuid() / 100000);
    Folders f;
    f.mod = std::string("/sdcard/ModData/") + kGame;
    f.inside = "/data/user/" + user + "/" + kGame + "/files";
    f.saves = std::string("/sdcard/Android/data/") + kGame + "/files/SaveData";
    return f;
}

Outside outside() {
    Outside o;
    o.log = to_android;
    o.open_socket = [](u16 port) -> std::unique_ptr<net::DatagramSocket> { return net::UdpSocket::open(port); };
    o.networks = [] { return net::local_networks(); };
    o.make_game = make_game;
    o.player = game_side::player;
    o.profile = game_side::profile;
    o.hooks_of_the_awake = il2::hooks_of_the_awake;
    link_headset(o);
    link_scores(o);
    link_features(o);
    return o;
}

void tell_about_the_save() {
    if (g_save.result == SaveBack::Result::Done) COOP_INFO("the save %s is back: %d files", g_save.note.c_str(), g_save.files);
    else COOP_ERROR("the save could not be put back: %s", g_save.note.c_str());
}

/// Here and not at the start of the mod: the first scene is not there yet, and with it the game reads its saves.
void put_save_back() {
    const Folders where = folders();
    if (files::exists(where.mod + "/coop-disabled")) return;
    g_save = put_saves_back(where.mod + "/coop-restore", where.saves.substr(0, where.saves.rfind('/')));
    if (g_save.result != SaveBack::Result::Nothing) tell_about_the_save();
}

void start() {
    const Folders where = folders();
    if (files::exists(where.mod + "/coop-disabled")) {
        COOP_INFO("coop-disabled is there: the mod does nothing");
        return;
    }
    stay_loaded();
    // First the journal, then the game: whatever crashes from here on is known at the next start.
    auto mod = std::make_unique<Mod>(outside());
    if (!mod->begin(where, {game_side::build_id(nullptr), game_side::build_id("libil2cpp.so")})) return;
    g_mod = mod.release();
    if (!game_side::connect()) return COOP_ERROR("the mod cannot work with this version of the game");
    g_mod->set_game_version(game_side::version());
    add_features(*g_mod);
    g_mod->install();
    COOP_INFO("il2: %d methods hooked", il2::hooked_methods());
    game_side::begin_frames(*g_mod);
    COOP_INFO("started");
    if (g_save.result == SaveBack::Result::Nothing) return;
    tell_about_the_save();  // once more: now there is a file for it
    app::toast("Co-op", g_save.result == SaveBack::Result::Done ? "Your save is back." : ("Your save could not be put back: " + g_save.note).c_str());
}

}  // namespace

#define COOP_ENTRY extern "C" __attribute__((visibility("default")))

COOP_ENTRY void setup(ModInfo* info) noexcept {
    log::set_sink(to_android);
    if (info != nullptr) *info = {kTag, kVersion, 0};
    guard(g_start, "put the save back", put_save_back);
}

COOP_ENTRY void late_load() noexcept {
    static bool started = false;
    if (started) return;
    started = true;
    guard(g_start, "start", start);
}

// Nothing of the game is touched here, and nothing is taken back: what still runs on the game's thread keeps
// the rules of the session to the end, above all those about what may be saved.
COOP_ENTRY void unload() noexcept {
    if (g_mod) g_mod->goodbye();
}

#endif
