// The machine part of hook.hpp for arm64 Android: And64InlineHook moves the first instructions of
// the target, this file provides the memory, the checks and a small stub in front of the detour.
#include <elf.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <vector>

#include "And64InlineHook.hpp"
#include "il2/hook.hpp"

namespace il2 {

namespace {

constexpr size_t kPatchBytes = 20;   // the most the library overwrites
constexpr size_t kSlotBytes = 256;   // moved instructions, then the stub
constexpr size_t kStubAt = 200;      // the library needs less than this for five instructions

struct Patched {
    u8* target;
    u8 before[kPatchBytes];
};
std::vector<Patched> g_patched;
u8* g_page = nullptr;
size_t g_used = 0;

size_t page_size() {
    static const size_t size = size_t(sysconf(_SC_PAGESIZE));
    return size;
}

bool protect(void* at, size_t bytes, int how) {
    const uintptr_t mask = page_size() - 1, from = uintptr_t(at) & ~mask, to = (uintptr_t(at) + bytes + mask) & ~mask;
    return mprotect(reinterpret_cast<void*>(from), to - from, how) == 0;
}

void flush(void* at, size_t bytes) { __builtin___clear_cache(static_cast<char*>(at), static_cast<char*>(at) + bytes); }

// ---- where a function ends, from the unwind table of its library

struct Search {
    uintptr_t code;
    uintptr_t start = 0, size = 0;
};

int search_library(dl_phdr_info* info, size_t, void* data) {
    auto& s = *static_cast<Search*>(data);
    const ElfW(Phdr)* table = nullptr;
    bool here = false;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)& p = info->dlpi_phdr[i];
        if (p.p_type == PT_LOAD) here |= s.code - (info->dlpi_addr + p.p_vaddr) < p.p_memsz;
        if (p.p_type == PT_GNU_EH_FRAME) table = &p;
    }
    if (!here) return 0;
    if (table == nullptr) return 1;
    // Header: version, three encodings, pointer to .eh_frame (4), count (4), then pairs of offsets
    // (function, its record), sorted. Only the encodings that lld writes are read.
    const auto* head = reinterpret_cast<const u8*>(info->dlpi_addr + table->p_vaddr);
    if (head[0] != 1 || head[2] != 0x03 || head[3] != 0x3B) return 1;
    u32 count;
    std::memcpy(&count, head + 8, 4);
    const auto* pairs = reinterpret_cast<const i32*>(head + 12);
    const auto wanted = i64(s.code) - i64(uintptr_t(head));
    u32 low = 0, high = count;
    while (low < high) {
        const u32 mid = (low + high) / 2;
        if (pairs[2 * mid] <= wanted) low = mid + 1;
        else high = mid;
    }
    if (low == 0) return 1;
    const u8* record = head + pairs[2 * (low - 1) + 1];
    u32 range;
    std::memcpy(&range, record + 12, 4);  // length, CIE, start, size
    s.start = uintptr_t(head) + uintptr_t(i64(pairs[2 * (low - 1)]));
    s.size = range;
    return 1;
}

/// Size of the function that starts at `code`; 0 when it is not known.
size_t function_size(const void* code) {
    Search s{uintptr_t(code)};
    dl_iterate_phdr(search_library, &s);
    return s.start == s.code ? s.size : 0;
}

// ---- may these instructions be moved?

enum class Jump : u8 { None, Conditional, Ends, Calls };

Jump kind_of(u32 w, i64& distance) {
    distance = 0;
    if ((w & 0xFC000000u) == 0x14000000u) {
        distance = i64(i32(w << 6) >> 6) * 4;
        return Jump::Ends;  // b
    }
    if ((w & 0xFC000000u) == 0x94000000u || (w & 0xFFFFFC1Fu) == 0xD63F0000u) return Jump::Calls;               // bl, blr
    if ((w & 0xFFFFFC1Fu) == 0xD61F0000u || (w & 0xFFFFFC1Fu) == 0xD65F0000u) return Jump::Ends;                // br, ret
    if ((w & 0xFFE0001Fu) == 0xD4200000u || w < 0x10000u) return Jump::Ends;                                    // brk, udf
    if ((w & 0xFF000010u) == 0x54000000u || (w & 0x7E000000u) == 0x34000000u) {                                 // b.cond, cbz
        distance = i64(i32(w << 8) >> 13) * 4;
        return Jump::Conditional;
    }
    if ((w & 0x7E000000u) == 0x36000000u) {  // tbz
        distance = i64(i32(w << 13) >> 18) * 4;
        return Jump::Conditional;
    }
    return Jump::None;
}

/// Does the instruction name x16 or x17? The way back from the moved instructions goes through x17, so
/// they must not have put anything in there. (tools/bindgen/machine.py has the same rules.)
bool names_scratch(u32 w) {
    const auto scratch = [&](int shift) { return (w >> shift & 30) == 16; };
    const bool d = scratch(0), n = scratch(5), a = scratch(10), m = scratch(16), vector = w >> 26 & 1;
    const u32 group = w >> 25 & 15;
    if (group == 8 || group == 9) {  // with an immediate
        const u32 kind = w >> 23 & 7;
        return d || (n && kind != 0 && kind != 1 && kind != 5) || (m && kind == 7);
    }
    if (group == 10 || group == 11) {  // branches and system
        if ((w & 0x7C000000u) == 0x34000000u || (w & 0xFFD00000u) == 0xD5100000u) return d;
        return n && (w & 0xFE000000u) == 0xD6000000u;
    }
    if ((group & 5) == 4) {  // loads and stores
        switch (w >> 28 & 3) {
            case 1: return d && !vector;
            case 2: return n || ((d || a) && !vector);
            case 3: return n || (d && !vector) || (m && (w & 0x01200C00u) == 0x00200800u);
            default: return n || m || ((d || a) && !vector);
        }
    }
    if ((group & 7) == 5) {  // with registers
        if ((w >> 21 & 0xFF) == 0xD2) return n || (m && !(w & 0x800));
        if ((w >> 21 & 0x3FF) == 0x2D6) return d || n;
        return d || n || m || (a && (w >> 24 & 31) == 27);
    }
    if ((w & 0x5F20FC00u) == 0x1E200000u || (w & 0x5F200000u) == 0x1E000000u) {  // float and general
        const u32 how = w >> 16 & 7;
        return how == 2 || how == 3 || how == 7 ? n : d;
    }
    if ((w & 0x9FE08400u) == 0x0E000400u) {  // vector elements and general
        const u32 how = w >> 11 & 15;
        return ((how == 1 || how == 3) && n) || ((how == 5 || how == 7) && d);
    }
    return false;
}

bool movable(const u32* code, size_t size, std::string& why) {
    if (size != 0 && size < kPatchBytes) {
        why = "its code is only " + std::to_string(size) + " bytes long";
        return false;
    }
    if (code[0] == 0x58000051u || code[1] == 0x58000051u) {
        why = "something else has hooked it already";
        return false;
    }
    i64 distance;
    for (size_t i = 0; i < kPatchBytes / 4; i++) {
        const Jump j = kind_of(code[i], distance);
        if (j == Jump::Calls || (j == Jump::Ends && i + 1 < kPatchBytes / 4)) {
            why = "its first instructions leave the function";
            return false;
        }
        if (names_scratch(code[i])) {
            why = "its first instructions use the registers that the detour needs";
            return false;
        }
        if ((code[i] & 0x3B000000u) == 0x18000000u) {
            why = "its first instructions read a constant next to them";  // the library gets lower addresses wrong
            return false;
        }
    }
    for (size_t i = 0; i < size / 4; i++) {
        if (kind_of(code[i], distance) == Jump::None || distance == 0) continue;
        const i64 to = i64(i * 4) + distance;
        if (to >= 0 && to < i64(kPatchBytes)) {
            why = "its code jumps back into its first instructions";
            return false;
        }
    }
    return true;
}

u8* new_slot() {
    if (g_page == nullptr || g_used + kSlotBytes > page_size()) {
        void* page = mmap(nullptr, page_size(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (page == MAP_FAILED) return nullptr;
        g_page = static_cast<u8*>(page);
        g_used = 0;
    }
    u8* slot = g_page + g_used;
    g_used += kSlotBytes;
    return slot;
}

/// Goes to the detour while `*active` is not zero, else straight to the moved instructions.
/// Touches only x16 and x17, which belong to nobody at the entry of a function.
void write_stub(u8* at, const int* active, const void* detour, const void* original) {
    const u32 code[] = {
        0x580000D0,  // ldr  x16, active
        0xB9400210,  // ldr  w16, [x16]
        0x580000D1,  // ldr  x17, detour
        0x35000050,  // cbnz w16, 1f
        0x580000D1,  // ldr  x17, original
        0xD61F0220,  // 1: br x17
    };
    std::memcpy(at, code, sizeof code);
    const void* data[] = {active, detour, original};
    std::memcpy(at + sizeof code, data, sizeof data);
}

bool install(void* target, void* detour, const int* active, void** original, std::string& why) {
    if (!movable(static_cast<const u32*>(target), function_size(target), why)) return false;
    u8* slot = new_slot();
    if (slot == nullptr || !protect(slot, kSlotBytes, PROT_READ | PROT_WRITE | PROT_EXEC)) {
        why = std::string("no executable memory (") + std::strerror(errno) + ")";
        return false;
    }
    Patched p{static_cast<u8*>(target), {}};
    std::memcpy(p.before, target, kPatchBytes);
    u8* stub = slot + kStubAt;
    *original = slot;
    write_stub(stub, active, detour, slot);
    flush(stub, kSlotBytes - kStubAt);
    void* moved = A64HookFunctionV(target, stub, slot, kStubAt);
    protect(target, kPatchBytes, PROT_READ | PROT_EXEC);
    protect(slot, kSlotBytes, PROT_READ | PROT_EXEC);
    if (moved == nullptr) {
        why = std::string("its memory could not be written (") + std::strerror(errno) + ")";
        return false;
    }
    g_patched.push_back(p);
    return true;
}

bool remove(void* target) {
    for (size_t i = 0; i < g_patched.size(); i++) {
        const Patched& p = g_patched[i];
        if (p.target != target) continue;
        if (!protect(target, kPatchBytes, PROT_READ | PROT_WRITE | PROT_EXEC)) return false;
        std::memcpy(target, p.before, kPatchBytes);
        flush(target, kPatchBytes);
        protect(target, kPatchBytes, PROT_READ | PROT_EXEC);
        g_patched.erase(g_patched.begin() + long(i));
        return true;
    }
    return false;
}

}  // namespace

HookBackend hook_backend = {install, remove};

}  // namespace il2
