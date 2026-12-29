// init() on the headset: where libil2cpp.so is, and which build of the game it belongs to.
#include <dlfcn.h>
#include <link.h>

#include <cstring>

#include "base/log.hpp"
#include "gen/build.hpp"
#include "il2/runtime.hpp"

namespace il2 {

namespace {

void* find_library() {
    // The mod loader (Scotland2) keeps the handle it opened the library with.
    if (auto** kept = static_cast<void**>(dlsym(RTLD_DEFAULT, "modloader_libil2cpp_handle")); kept && *kept) return *kept;
    // Loaded already under its name; RTLD_NOLOAD never loads a second copy.
    if (void* open = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD)) return open;
    using Path = const char* (*)();
    if (auto path = reinterpret_cast<Path>(dlsym(RTLD_DEFAULT, "modloader_get_libil2cpp_path")); path && path())
        if (void* open = dlopen(path(), RTLD_NOW | RTLD_NOLOAD)) return open;
    return dlsym(RTLD_DEFAULT, "il2cpp_domain_get") ? RTLD_DEFAULT : nullptr;
}

struct BuildIdSearch {
    uintptr_t code;
    std::string id;
};

int read_build_id(dl_phdr_info* info, size_t, void* data) {
    auto& s = *static_cast<BuildIdSearch*>(data);
    bool here = false;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)& p = info->dlpi_phdr[i];
        here |= p.p_type == PT_LOAD && s.code - (info->dlpi_addr + p.p_vaddr) < p.p_memsz;
    }
    if (!here) return 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)& p = info->dlpi_phdr[i];
        if (p.p_type != PT_NOTE) continue;
        const char* at = reinterpret_cast<const char*>(info->dlpi_addr + p.p_vaddr);
        const char* const end = at + p.p_memsz;
        while (at + sizeof(ElfW(Nhdr)) <= end) {
            ElfW(Nhdr) note;
            std::memcpy(&note, at, sizeof note);
            const char* name = at + sizeof note;
            const char* content = name + ((note.n_namesz + 3) & ~3u);
            at = content + ((note.n_descsz + 3) & ~3u);
            if (note.n_type != NT_GNU_BUILD_ID || note.n_namesz != 4 || std::memcmp(name, "GNU", 4) != 0) continue;
            for (u32 k = 0; k < note.n_descsz; k++) {
                constexpr char digits[] = "0123456789abcdef";
                (s.id += digits[u8(content[k]) >> 4]) += digits[content[k] & 15];
            }
        }
    }
    return 1;
}

}  // namespace

std::string build_id() {
    BuildIdSearch s{reinterpret_cast<uintptr_t>(api.domain_get), {}};
    dl_iterate_phdr(read_build_id, &s);
    return s.id;
}

void init() {
    void* library = find_library();
    if (library == nullptr) fail("libil2cpp.so is not loaded in this process, or not visible to the mod");
    Api table;
    const std::string missing = fill_api(table, [](void* from, const char* name) { return dlsym(from, name); }, library);
    if (!missing.empty()) fail("libil2cpp.so lacks %s", missing.c_str());
    if (table.thread_current() == nullptr) fail("this thread is not known to the game's runtime");
    init(table);
    const std::string id = build_id();
    if (id == game::kBuildId) COOP_INFO("il2: ready, game build %.12s", id.c_str());
    else COOP_WARN("il2: this is game build %.12s, the mod was made from %.12s: things can be missing", id.c_str(), game::kBuildId);
}

}  // namespace il2
