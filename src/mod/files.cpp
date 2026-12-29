#include "mod/files.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <memory>
#include <set>

#include "base/mutation.hpp"

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace coop::mod::files {

namespace fs = std::filesystem;

namespace {

struct Close {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, Close>;

/// Number in front of "_", or 0 when the name is not one of ours.
u32 number_of(const std::string& name) {
    size_t digits = 0;
    u32 number = 0;
    while (digits < name.size() && name[digits] >= '0' && name[digits] <= '9' && digits < 9) number = number * 10 + u32(name[digits++] - '0');
    return digits >= 4 && digits < name.size() && name[digits] == '_' ? number : 0;
}

/// Everything has been handed to the system; now it is to reach the disk.
bool to_the_disk(std::FILE* file) {
#if defined(_WIN32)
    return _commit(_fileno(file)) == 0;
#else
    return fsync(fileno(file)) == 0;
#endif
}

}  // namespace

Read read(const std::string& path, std::string& content, size_t most) {
    content.clear();
    errno = 0;
    const File file(std::fopen(path.c_str(), "rb"));
    if (!file) return errno == ENOENT || errno == ENOTDIR ? Read::Missing : Read::Failed;
    char piece[4096];
    while (content.size() <= most) {
        const size_t size = std::fread(piece, 1, sizeof piece, file.get());
        if (size == 0) break;
        content.append(piece, size);
    }
    if (!std::ferror(file.get()) && content.size() <= most) return Read::Ok;
    content.clear();
    return Read::Failed;
}

bool write(const std::string& path, std::string_view content, bool settled) {
    const std::string beside = path + ".new";
    {
        File file(std::fopen(beside.c_str(), "wb"));
        if (!file) return false;
        bool ok = std::fwrite(content.data(), 1, content.size(), file.get()) == content.size();
        ok = std::fflush(file.get()) == 0 && ok;
        if (settled) ok = to_the_disk(file.get()) && ok;  // or the name could reach the disk before the content
        ok = std::fclose(file.release()) == 0 && ok;
        if (!ok) {
            std::remove(beside.c_str());
            return false;
        }
    }
    std::error_code error;
    fs::rename(beside, path, error);
    if (error) std::remove(beside.c_str());
    return !error;
}

bool settle(const std::string& path) {
    const File file(std::fopen(path.c_str(), "rb+"));
    return file && to_the_disk(file.get());
}

bool exists(const std::string& path) {
    std::error_code error;
    return fs::exists(path, error);
}

bool make_folder(const std::string& path) {
    std::error_code error;
    fs::create_directories(path, error);
    return fs::is_directory(path, error);
}

bool remove(const std::string& path) {
    std::error_code error;
    fs::remove_all(path, error);
    return !fs::exists(path, error);
}

bool rename(const std::string& from, const std::string& to) {
    std::error_code error;
    if (fs::exists(to, error)) return false;
    fs::rename(from, to, error);
    return !error;
}

std::string without_its_name(const std::string& path) {
    if (COOP_MUT("his_files_are_named")) return path;
    const size_t folder = path.find('/');
    return folder == path.npos ? "a file" : "a file in " + path.substr(0, folder);
}

std::vector<Numbered> numbered(const std::string& folder) {
    std::vector<Numbered> found;
    std::error_code error;
    for (fs::directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) {
        const std::string name = at->path().filename().string();
        if (const u32 number = number_of(name)) found.push_back({number, name});
    }
    std::sort(found.begin(), found.end(), [](const Numbered& a, const Numbered& b) { return a.number != b.number ? a.number < b.number : a.name < b.name; });
    return found;
}

std::string next_name(const std::string& folder) {
    const std::vector<Numbered> there = numbered(folder);
    const std::time_t now = std::time(nullptr);
    std::tm parts{};
#if defined(_WIN32)
    localtime_s(&parts, &now);
#else
    localtime_r(&now, &parts);
#endif
    char name[48];
    std::snprintf(name, sizeof name, "%04u_%04d-%02d-%02d_%02d-%02d", there.empty() ? 1u : there.back().number + 1, parts.tm_year + 1900,
                  parts.tm_mon + 1, parts.tm_mday, parts.tm_hour, parts.tm_min);
    return name;
}

void keep_newest(const std::string& folder, int numbers) {
    const std::vector<Numbered> there = numbered(folder);
    std::set<u32> kept;
    for (auto at = there.rbegin(); at != there.rend(); ++at) {
        if (int(kept.size()) < numbers || kept.count(at->number)) kept.insert(at->number);
        else if (!COOP_MUT("nothing_is_removed")) remove(folder + "/" + at->name);
    }
}

}  // namespace coop::mod::files
