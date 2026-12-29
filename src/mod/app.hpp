// What the functions of app:: (module.hpp) answer from.
#pragma once

#include "mod/modules.hpp"

namespace coop::mod {

struct App {
    Modules* modules = nullptr;  // null: before the start and after the end
    Frame frame;
    void (*toast)(const char* title, const char* text) = nullptr;
    bool (*has_read)(const char* title, const char* text, bool briefly) = nullptr;  // null: nothing can be said, so nobody waits for it
    // The leaderboards. Without a mod nothing counts, and no day is known.
    bool (*attempt)() = nullptr;
    bool (*day_used)(i32 day) = nullptr;
    void (*use_day)(i32 day) = nullptr;
    void (*end_day)(i32 day) = nullptr;
    bool (*day_counts)(i32 day) = nullptr;
    bool (*had_day)(i32 day) = nullptr;
    bool (*day_again)() = nullptr;
};
/// Filled by the mod, or by a test.
extern App g_app;

}  // namespace coop::mod
