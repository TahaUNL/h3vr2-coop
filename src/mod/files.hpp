// Files of the mod that are read and written whole, and folders in which only the newest entries are kept.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "base/types.hpp"

namespace coop::mod::files {

enum class Read : u8 {
    Ok,
    Missing,
    Failed,  // it is there, but there is no permission, or it is larger than expected
};
Read read(const std::string& path, std::string& content, size_t most);
/// Afterwards the file has the new content or still the old one, never half of it. `settled`: also when the battery is empty a moment
/// later. That can take 50 ms; without it settle() has to follow.
bool write(const std::string& path, std::string_view content, bool settled = true);
/// What was written into the file, by whomever, is on the disk afterwards. False: there is no such file, or no permission.
bool settle(const std::string& path);

bool exists(const std::string& path);
/// What the log says of a file in a folder of saves: some of them the player has named. "a file in Vault" for "Vault/Ben.json".
std::string without_its_name(const std::string& path);
/// With all folders above it. True when it is there afterwards.
bool make_folder(const std::string& path);
/// A file, or a folder with everything in it. False when something is left.
bool remove(const std::string& path);
/// Fails when `to` is there already.
bool rename(const std::string& from, const std::string& to);

/// An entry of a folder whose name begins with a running number: "0042_2026-12-23_21-04.log".
struct Numbered {
    u32 number = 0;
    std::string name;
};
/// By number, the oldest first. Other entries of the folder are left out.
std::vector<Numbered> numbered(const std::string& folder);
/// Name for the next entry: the number after the highest one, and the time of day. Without an ending.
std::string next_name(const std::string& folder);
/// Removes the oldest, until the entries of at most `numbers` different numbers are left.
void keep_newest(const std::string& folder, int numbers);

}  // namespace coop::mod::files
