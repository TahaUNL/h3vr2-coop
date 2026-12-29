#include "il2/api.hpp"

namespace il2 {

Api api;

std::string fill_api(Api& table, void* (*symbol)(void*, const char*), void* library) {
    std::string missing;
#define IL2_LOAD(ret, name, args)                                                          \
    table.name = reinterpret_cast<ret(*) args>(symbol(library, "il2cpp_" #name));          \
    if (table.name == nullptr) missing += std::string(missing.empty() ? "" : " ") + "il2cpp_" #name;
    IL2_EXPORTS(IL2_LOAD)
#undef IL2_LOAD
    return missing;
}

}  // namespace il2
