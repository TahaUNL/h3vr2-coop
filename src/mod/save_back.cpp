#include "mod/save_back.hpp"

#include <algorithm>
#include <filesystem>
#include <string_view>
#include <vector>

#include "base/mutation.hpp"
#include "mod/files.hpp"

namespace coop::mod {

namespace fs = std::filesystem;

namespace {

constexpr size_t kMostBytes = 64 << 20;  // of one file

/// All files below it, with "/". Nothing when it cannot be looked through.
bool list(const std::string& folder, std::vector<std::string>& names) {
    std::error_code error;
    if (!fs::exists(folder, error)) return true;
    for (fs::recursive_directory_iterator at(folder, error), end; !error && at != end; at.increment(error))
        if (at->is_regular_file(error)) names.push_back(at->path().lexically_relative(folder).generic_string());
    std::sort(names.begin(), names.end());
    return !error;
}

/// Empty: every file is there now, as it was. Else what went wrong.
std::string copy(const std::string& from, const std::string& to, const std::vector<std::string>& names) {
    std::string content, written;
    for (const std::string& name : names) {
        const std::string target = to + "/" + name;
        if (files::read(from + "/" + name, content, kMostBytes) != files::Read::Ok) return "cannot read " + files::without_its_name(name);
        if (!files::make_folder(fs::path(target).parent_path().string()) || !files::write(target, content)) return "cannot write " + files::without_its_name(name);
        if (files::read(target, written, kMostBytes) != files::Read::Ok || written != content) return "not the same: " + files::without_its_name(name);
    }
    return "";
}

std::string line(std::string_view text, int number) {
    for (; number > 0; number--) {
        const size_t end = text.find('\n');
        if (end == text.npos) return "";
        text.remove_prefix(end + 1);
    }
    text = text.substr(0, text.find('\n'));
    if (text.ends_with('\r')) text.remove_suffix(1);
    return std::string(text);
}

}  // namespace

SaveBack put_saves_back(const std::string& from, const std::string& into) {
    SaveBack out;
    std::string ready, done;
    if (files::read(from + "/ready", ready, 4096) != files::Read::Ok) return out;
    const std::string id = line(ready, 0), saves = into + "/SaveData", unfinished = into + "/SaveData.part", last = into + "/coop-restored";
    const auto away = [&] {
        const std::string mod = fs::path(from).parent_path().string();
        std::string name = files::next_name(mod);  // the time of day is all that counts of it
        return files::rename(from, mod + "/coop-restored-" + name.substr(name.find('_') + 1)) || files::remove(from + "/ready");
    };
    // It was carried over, and the installer's folder could not be put away then. Once more would undo what he has played since.
    if (files::read(last, done, 4096) == files::Read::Ok && done == id && !COOP_MUT("saves_come_back_twice")) {
        away();
        return out;
    }

    out.result = SaveBack::Result::Failed;
    if (id.empty() || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != id.npos) return out.note = "the backup has no name", out;
    std::vector<std::string> names, vault;
    if (!list(from + "/SaveData", names) || !list(from + "/Vault", vault)) return out.note = "cannot look through the backup", out;
    if (std::to_string(names.size() + vault.size()) != line(ready, 1) && !COOP_MUT("half_a_backup_will_do")) return out.note = "the backup is not complete", out;
    if (!names.empty()) {
        files::remove(unfinished);
        if (out.note = copy(from + "/SaveData", unfinished, names); !out.note.empty()) {
            files::remove(unfinished);
            return out;
        }
    }
    if (out.note = copy(from + "/Vault", into + "/Vault", vault); !out.note.empty()) return out;
    if (!names.empty()) {
        std::string aside = saves + ".before-" + id;
        for (int i = 2; files::exists(aside); i++) aside = saves + ".before-" + id + "-" + std::to_string(i);
        if (files::exists(saves) && !(COOP_MUT("the_old_save_goes") ? files::remove(saves) : files::rename(saves, aside))) return out.note = "the save that is there cannot be moved", out;
        if (!files::rename(unfinished, saves)) return out.note = "cannot rename", out;
    }
    files::write(last, id);
    away();
    out.result = SaveBack::Result::Done;
    out.files = int(names.size() + vault.size());
    out.note = id;
    return out;
}

}  // namespace coop::mod
