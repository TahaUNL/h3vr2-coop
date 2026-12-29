// The copy of the saves: complete or not there, three of them, and never a change in the save folder. And the way back of a save after
// a fresh installation: once, whole, and nothing that was there is lost.
#include <map>

#include "helpers.hpp"
#include "mod/files.hpp"
#include "mod/save_back.hpp"
#include "mod/save_copy.hpp"

using namespace coop;
using namespace coop::mod;
namespace fs = std::filesystem;
using Result = SaveCopy::Result;

namespace {

struct Bench {
    TestFolder folder;
    std::string saves = folder / "SaveData", copies = folder / "mod/saves";

    explicit Bench(const std::string& name) : folder(name) {
        write_all(saves + "/Profile0/footlong.base/Economy.json.gz", std::string("\x1f\x8b\0money", 8));
        write_all(saves + "/Profile0/footlong.base/Flags.json.gz", "flags");
        write_all(saves + "/Profile1/footlong.base/Economy.json.gz", "");
        fs::create_directories(saves + "/Global");
    }
    static std::map<std::string, std::string> content(const std::string& of) {
        std::map<std::string, std::string> all;
        for (const auto& at : fs::recursive_directory_iterator(of))
            if (at.is_regular_file()) all[at.path().lexically_relative(of).generic_string()] = read_all(at.path().string());
        return all;
    }
    std::vector<std::string> names() {
        std::vector<std::string> out;
        for (const files::Numbered& n : files::numbered(copies)) out.push_back(n.name);
        return out;
    }
};

}  // namespace

TEST(Saves_TheCopyIsComplete) {
    Bench b("saves-complete");
    const auto before = Bench::content(b.saves);
    const auto time = fs::last_write_time(b.saves + "/Profile0/footlong.base/Flags.json.gz");
    const SaveCopy copy = copy_saves(b.saves, b.copies);
    CHECK(copy.result == Result::Made && copy.files == 3 && copy.bytes == 13);
    REQUIRE(b.names().size() == 1);
    CHECK_EQ(b.names()[0], copy.note);
    CHECK(Bench::content(b.copies + "/" + copy.note) == before);
    CHECK(Bench::content(b.saves) == before && fs::last_write_time(b.saves + "/Profile0/footlong.base/Flags.json.gz") == time);
}

TEST(Saves_ThreeDifferentOnesAreKept) {
    Bench b("saves-three");
    for (int i = 0; i < 5; i++) {
        write_all(b.saves + "/Profile0/footlong.base/Economy.json.gz", "money " + std::to_string(i));
        CHECK(copy_saves(b.saves, b.copies).result == Result::Made);
        CHECK(copy_saves(b.saves, b.copies).result == Result::Unchanged);  // a start without a change costs no old copy
    }
    const std::vector<std::string> names = b.names();
    REQUIRE(names.size() == 3);
    for (int i = 0; i < 3; i++)
        CHECK_EQ(read_all(b.copies + "/" + names[size_t(i)] + "/Profile0/footlong.base/Economy.json.gz"), "money " + std::to_string(i + 2));
    fs::rename(b.saves + "/Profile0/footlong.base/Flags.json.gz", b.saves + "/Profile0/footlong.base/Flag.json.gz");
    CHECK(copy_saves(b.saves, b.copies).result == Result::Made);  // another name is a change too
}

TEST(Saves_WhatWasInterruptedIsRemoved) {
    Bench b("saves-interrupted");
    write_all(b.copies + "/0007_2026-12-23_21-04_0123456789abcdef.part/Profile0/x", "half");
    write_all(b.copies + "/notes.txt", "mine");
    CHECK(copy_saves(b.saves, b.copies).result == Result::Made);
    CHECK_EQ(b.names().size(), size_t(1));
    CHECK_EQ(read_all(b.copies + "/notes.txt"), std::string("mine"));
}

TEST(Saves_NothingToCopyAndNowhereToCopyTo) {
    Bench b("saves-nowhere");
    CHECK(copy_saves(b.folder / "not-there", b.copies).result == Result::Nothing);
    fs::create_directories(b.folder / "empty/Global");
    CHECK(copy_saves(b.folder / "empty", b.copies).result == Result::Nothing);
    CHECK(!files::exists(b.copies));
    write_all(b.folder / "file", "x");
    CHECK(copy_saves(b.saves, b.folder / "file/copies").result == Result::Failed);

    // Never into the save folder, however the path is written.
    const auto before = Bench::content(b.saves);
    for (const std::string& into : {b.saves, b.saves + "/copies", b.saves + "/../SaveData/copies", b.folder.path})
        CHECK_MSG(copy_saves(b.saves, into).result == Result::Failed, "%s", into.c_str());
    CHECK(Bench::content(b.saves) == before);
    CHECK(copy_saves(b.saves, b.saves + "-copies").result == Result::Made);  // the same beginning is another folder
}

TEST(Saves_AFolderThatCannotBeSaves) {
    Bench b("saves-huge");
    for (int i = 0; i < 2001; i++) write_all(b.saves + "/many/" + std::to_string(i), "");
    const SaveCopy copy = copy_saves(b.saves, b.copies);
    CHECK(copy.result == Result::Failed && !files::exists(b.copies));
}

// ---- the way back

namespace {
using Back = SaveBack::Result;

struct Installed {
    TestFolder folder;
    std::string mod = folder / "mod", from = mod + "/coop-restore", into = folder / "files";

    explicit Installed(const std::string& name) : folder(name) {
        write_all(from + "/SaveData/Profile0/footlong.base/Economy.json.gz", std::string("\x1f\x8b\0money", 8));
        write_all(from + "/SaveData/Profile1/footlong.base/Flags.json.gz", "");
        write_all(from + "/Vault/Objects/my gun.json.gz", "gun");
        ready(3);
        fs::create_directories(into);
    }
    void ready(int files) { write_all(from + "/ready", "kayit-20261224-0030\r\n" + std::to_string(files) + "\r\n"); }
    SaveBack run() { return put_saves_back(from, into); }
    std::string money() { return read_all(into + "/SaveData/Profile0/footlong.base/Economy.json.gz"); }
    int put_away() {
        int n = 0;
        for (const auto& at : fs::directory_iterator(mod)) n += at.path().filename().string().starts_with("coop-restored-");
        return n;
    }
};
}  // namespace

TEST(SaveBack_ComesBackOnce) {
    Installed b("back-once");
    const auto saves = Bench::content(b.from + "/SaveData"), vault = Bench::content(b.from + "/Vault");
    const SaveBack back = b.run();
    CHECK(back.result == Back::Done && back.files == 3 && back.note == "kayit-20261224-0030");
    CHECK(Bench::content(b.into + "/SaveData") == saves && Bench::content(b.into + "/Vault") == vault);
    CHECK(!files::exists(b.from) && b.put_away() == 1 && !files::exists(b.into + "/SaveData.part"));
    write_all(b.into + "/SaveData/Profile0/footlong.base/Economy.json.gz", "richer");
    CHECK(b.run().result == Back::Nothing && b.money() == "richer");
}

TEST(SaveBack_WhatWasThereIsMovedAside) {
    Installed b("back-aside");
    write_all(b.into + "/SaveData/Profile0/footlong.base/Economy.json.gz", "a new game");
    write_all(b.into + "/Vault/Objects/other.json.gz", "other");
    CHECK(b.run().result == Back::Done);
    CHECK_EQ(b.money(), std::string("\x1f\x8b\0money", 8));
    CHECK_EQ(read_all(b.into + "/SaveData.before-kayit-20261224-0030/Profile0/footlong.base/Economy.json.gz"), std::string("a new game"));
    CHECK(read_all(b.into + "/Vault/Objects/other.json.gz") == "other" && read_all(b.into + "/Vault/Objects/my gun.json.gz") == "gun");
}

TEST(SaveBack_OnlyAWholeOne) {
    Installed b("back-whole");
    write_all(b.into + "/SaveData/Profile0/footlong.base/Economy.json.gz", "a new game");
    b.ready(4);  // one file has not arrived
    CHECK(b.run().result == Back::Failed && b.money() == "a new game" && files::exists(b.from + "/ready"));
    write_all(b.from + "/ready", "../../elsewhere\n3\n");
    CHECK(b.run().result == Back::Failed && b.money() == "a new game");
    fs::remove(b.from + "/ready");
    CHECK(b.run().result == Back::Nothing && b.money() == "a new game");
    b.ready(3);
    CHECK(b.run().result == Back::Done);
}

TEST(SaveBack_AfterADeathInTheMiddle) {
    Installed b("back-interrupted");
    write_all(b.into + "/SaveData.part/Profile0/half", "ha");
    write_all(b.into + "/SaveData.before-kayit-20261224-0030/Profile0/x", "the first one");  // moved aside, and then it was over
    CHECK(b.run().result == Back::Done && !files::exists(b.into + "/SaveData/Profile0/half"));
    CHECK_EQ(read_all(b.into + "/SaveData.before-kayit-20261224-0030/Profile0/x"), std::string("the first one"));
    // It was carried over, and then it was over: the folder of the installer is still there.
    const auto saves = Bench::content(b.into + "/SaveData");
    write_all(b.from + "/SaveData/Profile0/footlong.base/Economy.json.gz", "old");
    b.ready(1);
    CHECK(b.run().result == Back::Nothing && Bench::content(b.into + "/SaveData") == saves && !files::exists(b.from + "/ready"));
}
