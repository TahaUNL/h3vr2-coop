// Every class, method and field of the game that the built mod refers to, and whether this game has
// them. The list comes from the code itself: a symbol is in it exactly when something uses it.
#pragma once

#include <string>
#include <vector>

#include "il2/bind.hpp"

namespace il2 {

struct Symbol {
    enum class Kind : u8 { Class, Method, Field };
    Kind kind;
    State state;
    std::string name;    // "Footlong.Player.Die(DamageSummary)"
    std::string detail;  // what is wrong, or where a moved field is now
};

/// All symbols with their state so far.
std::vector<Symbol> symbols();

/// Resolves all of them, so that the start-up log shows what is missing before anybody needs it.
/// Logs one line per problem and a summary. Nothing is thrown: a missing symbol throws where it is
/// used, so only the feature that needs it fails.
///
/// What has another value but the same shape cannot be noticed where it is used, and is only logged:
/// enumerators and constants (all of an enum or class whose header the mod includes), and structs that
/// have got a field more.
struct Resolved {
    int classes = 0, methods = 0, fields = 0, constants = 0;
    int missing = 0, moved = 0, different = 0;
};
Resolved resolve_all();

namespace detail {
/// Makes every slot unresolved again (init() does this).
void forget_all();
}  // namespace detail

}  // namespace il2
