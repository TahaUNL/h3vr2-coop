#include "mod/save_copy.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "mod/files.hpp"

namespace coop::mod {

namespace fs = std::filesystem;

namespace {

// Far more than the game has. A folder that is larger is not what we think it is.
constexpr size_t kMostFiles = 2000;
constexpr size_t kMostBytes = 64 << 20;
constexpr std::string_view kUnfinished = ".part";

struct Tree {
    struct File {
        std::string name;  // below the folder, with "/"
        std::string content;
    };
    std::vector<File> files;
    size_t bytes = 0;

    /// Empty: read. Otherwise what went wrong.
    std::string read(const std::string& folder) {
        std::error_code error;
        for (fs::recursive_directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) {
            if (at->is_symlink(error) || !at->is_regular_file(error)) continue;
            File file;
            file.name = at->path().lexically_relative(folder).generic_string();
            if (files::read(at->path().string(), file.content, kMostBytes) != files::Read::Ok) return "cannot read " + files::without_its_name(file.name);
            bytes += file.content.size();
            files.push_back(std::move(file));
            if (files.size() > kMostFiles || bytes > kMostBytes) return "the folder is larger than saves can be";
        }
        if (error) return error.message();
        std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.name < b.name; });
        return "";
    }

    u64 hash() const {
        Digest digest;
        for (const File& file : files)
            for (const std::string* part : {&file.name, &file.content}) digest.add(Bytes{reinterpret_cast<const u8*>(part->data()), part->size()}).add(part->size());
        return digest.value();
    }
};

bool is_inside(const std::string& folder, const std::string& outer) {
    std::error_code error;
    const fs::path relative = fs::weakly_canonical(folder, error).lexically_relative(fs::weakly_canonical(outer, error));
    return error || (!relative.empty() && *relative.begin() != "..");
}

}  // namespace

SaveCopy copy_saves(const std::string& saves, const std::string& into, int keep) {
    SaveCopy out;
    if (!files::exists(saves)) {
        out.result = SaveCopy::Result::Nothing;
        return out;
    }
    if (is_inside(into, saves) || is_inside(saves, into)) {
        out.note = "one folder is inside the other";
        return out;
    }
    Tree tree;
    if (out.note = tree.read(saves); !out.note.empty()) return out;
    out.files = int(tree.files.size());
    out.bytes = tree.bytes;
    if (tree.files.empty()) {
        out.result = SaveCopy::Result::Nothing;
        return out;
    }

    for (const files::Numbered& n : files::numbered(into))
        if (n.name.ends_with(kUnfinished) && !COOP_MUT("half_copies_stay")) files::remove(into + "/" + n.name);
    char hash[20];
    std::snprintf(hash, sizeof hash, "_%016llx", static_cast<unsigned long long>(tree.hash()));
    if (const auto there = files::numbered(into); !there.empty() && there.back().name.ends_with(hash) && !COOP_MUT("same_saves_again")) {
        out.result = SaveCopy::Result::Unchanged;
        out.note = there.back().name;
        return out;
    }

    const std::string name = files::next_name(into) + hash, unfinished = into + "/" + name + std::string(kUnfinished);
    auto give_up = [&](const char* why) {
        files::remove(unfinished);
        out.note = why;
        return out;
    };
    for (const Tree::File& file : tree.files) {
        const std::string path = unfinished + "/" + file.name;
        if (!files::make_folder(fs::path(path).parent_path().string()) || !files::write(path, file.content)) return give_up("cannot write");
    }
    Tree written;
    if (!written.read(unfinished).empty() || written.hash() != tree.hash()) return give_up("the copy is not the same");
    if (!files::rename(unfinished, into + "/" + name)) return give_up("cannot rename");
    files::keep_newest(into, keep);
    out.result = SaveCopy::Result::Made;
    out.note = name;
    return out;
}

}  // namespace coop::mod
