#if defined(__ANDROID__) && defined(__aarch64__)  // in the game; tests/mod/bionic.ps1 is Android on a PC

// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/AIManager.hpp"
#include "il2/direct.hpp"
#include "il2/il2.hpp"

#include "mod/headset_android.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <cstdlib>
#include <optional>

#include "game/scene/scene.hpp"
#include "mod/mod.hpp"

// The library of the headset in the game's own C#, as far as it is asked here, in the way of the generated headers. These leave its assembly out.
namespace game {
enum class OVRPlugin_PerfMetrics : coop::i32 {};
}
namespace il2 {
IL2_CLASS_OF(::game::OVRPlugin_PerfMetrics) = value_slot(class_slot("Oculus.VR.dll", "", "OVRPlugin/PerfMetrics"), 4, nullptr);
}
namespace game {
struct OVRPlugin {
    IL2_CLASS il2_class = ::il2::class_slot("Oculus.VR.dll", "", "OVRPlugin");
    struct M {
        using Metrics = OVRPlugin_PerfMetrics;
        struct IL2_DESCRIBE(IsPerfMetricsSupported, &il2_class, "IsPerfMetricsSupported", "OVRPlugin.PerfMetrics", "System.Boolean", (::il2::slots<Metrics>), (::il2::kStatic), Yes, bool(Metrics));
        struct IL2_DESCRIBE(GetPerfMetricsFloat, &il2_class, "GetPerfMetricsFloat", "OVRPlugin.PerfMetrics", "System.Nullable<System.Single>", (::il2::slots<Metrics, ::il2::Nullable<float>>), (::il2::kStatic), Yes,
                            ::il2::Nullable<float>(Metrics));
        struct IL2_DESCRIBE(GetPerfMetricsInt, &il2_class, "GetPerfMetricsInt", "OVRPlugin.PerfMetrics", "System.Nullable<System.Int32>", (::il2::slots<Metrics, ::il2::Nullable<coop::i32>>), (::il2::kStatic), Yes,
                            ::il2::Nullable<coop::i32>(Metrics));
    };
};
}  // namespace game

namespace coop::mod {
namespace {

using ::game::OVRPlugin;

/// At the start, and in the ordinary way: if the library is not there it says so here, with its name.
bool knows(Headset::Asked what) {
    void* arguments[] = {&what};
    return il2::invoke_as<bool>(OVRPlugin::M::IsPerfMetricsSupported::slot, nullptr, arguments);
}

/// Every second, so past the runtime, which would make an object for each answer. It copies what the library itself has read in the last frame.
template <class M, class T>
std::optional<T> answer(Headset::Asked what) {
    const il2::Nullable<T> value = il2::direct<M>(::game::OVRPlugin_PerfMetrics(what));
    return value.has ? std::optional<T>(value.value) : std::nullopt;
}

/// The number in a file of the system. Some headsets have it and some do not, or nobody may read it.
std::optional<float> clock(const char* path, float to_mhz) {
    const int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) return {};
    char text[32];
    const ssize_t length = read(file, text, sizeof text - 1);
    close(file);
    if (length <= 0) return {};
    text[length] = 0;
    return float(std::strtoll(text, nullptr, 10)) * to_mhz;
}

const char* place() {
    constexpr const char* kPlaces[] = {nullptr, "start screen", "hub", "level", "results", "sandbox", "range"};
    return kPlaces[size_t(scene::current().kind)];
}

/// Everybody who thinks, the dead too as long as they lie there: as the line of the enemies counts with others. In the hub these are the merchants.
int enemies() {
    if (scene::current().kind == scene::Kind::Hub) return -1;
    ::game::AIManager* manager = ::game::Singleton_1<::game::AIManager*>::_instance();
    return il2::alive(manager) && manager->sosigs() ? int(manager->sosigs()->size()) : -1;
}

}  // namespace

void link_headset(Outside& o) {
    o.headset.knows = knows;
    o.headset.number = answer<OVRPlugin::M::GetPerfMetricsFloat, float>;
    o.headset.count = answer<OVRPlugin::M::GetPerfMetricsInt, i32>;
    // The core that the headset's own line in the Android log speaks of.
    o.headset.cpu_clock = [] { return clock("/sys/devices/system/cpu/cpu4/cpufreq/scaling_cur_freq", 1e-3f); };
    o.headset.gpu_clock = [] { return clock("/sys/class/kgsl/kgsl-3d0/gpuclk", 1e-6f); };
    o.place = place;
    o.enemies = enemies;
}

}  // namespace coop::mod

#endif
