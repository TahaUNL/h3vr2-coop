// The player's own save comes back after a fresh installation. The installer cannot put it there itself: what is written over a
// cable into the folder of an app belongs to somebody else, and the game may not touch it. So the installer leaves it in the mod
// folder, and it is carried over from inside the game's process, before the game looks for its saves.
//
//     coop-restore/SaveData/...   as a whole: what is there already is moved aside, and never removed
//     coop-restore/Vault/...      its files join those that are there
//     coop-restore/ready          written last. First line: the name of this backup; second line: how many files it has
#pragma once

#include <string>

namespace coop::mod {

struct SaveBack {
    enum class Result {
        Nothing,  // no backup waits, or this one is back already
        Done,
        Failed,  // the save that was there is there still
    } result = Result::Nothing;
    int files = 0;
    std::string note;  // the name of the backup, or what went wrong
};

/// `from`: the folder of the installer. `into`: the folder of the game that SaveData is in.
SaveBack put_saves_back(const std::string& from, const std::string& into);

}  // namespace coop::mod
