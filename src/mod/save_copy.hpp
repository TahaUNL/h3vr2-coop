// A copy of the game's saves, made before the first session after a start of the game. The mod never
// writes a save; but the game writes its files in place, and a process that ends in the wrong moment
// leaves half a file behind.
#pragma once

#include <string>

namespace coop::mod {

struct SaveCopy {
    enum class Result {
        Made,
        Unchanged,  // the newest copy has the same content already, so no older one is lost for it
        Nothing,    // there are no saves
        Failed,
    } result = Result::Failed;
    int files = 0;
    size_t bytes = 0;
    std::string note;  // the name of the copy, or what went wrong
};

/// Copies everything in `saves` to a new folder in `into` and removes the oldest copies there, until
/// `keep` are left. Reads only in `saves`. A copy that could not be finished is removed again.
SaveCopy copy_saves(const std::string& saves, const std::string& into, int keep = 3);

}  // namespace coop::mod
