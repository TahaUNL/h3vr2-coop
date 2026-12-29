// Runs that were played together: what stands in the file about them, and when it is written.
#include "helpers.hpp"
#include "mod/files.hpp"
#include "mod/notes.hpp"

using namespace coop;
using namespace coop::mod;

namespace {

Note note_of(int profile, u64 run) {
    Note n;
    n.run = run;
    n.profile = u8(profile);
    n.hosted = profile == 1;
    n.players = u8(2 + profile % 3);
    n.biome = profile;
    n.stage = 3;
    n.when = 1'800'000'000 + profile;
    n.place = "Habs";
    n.names = {"Hanna", "佐藤 さくら"};
    n.about = {std::string("\0\x01\xFF", 3), ""};
    n.shapes = {letters::Shapes::Unsaid, letters::Shapes(1 + profile)};
    n.addresses = {{net::ipv4(100, 64, 1, 2), 47777}, {net::ipv4(192, 168, 1, 20), 48000}};
    n.world.assign(size_t(300 * (profile + 1)), u8(profile + 7));
    return n;
}

std::vector<Note> read_back(const std::string& path) {
    Notes notes;
    notes.load(path);
    std::vector<Note> all;
    for (int p = 0; p < kProfiles; p++)
        if (const Note* n = notes.of(p)) all.push_back(*n);
    return all;
}

}  // namespace

TEST(Notes_OneForEachProfile) {
    TestLog log;
    TestFolder folder("notes");
    const std::string path = folder / "coop-runs.bin";
    Notes notes;
    notes.load(path);
    CHECK(notes.of(0) == nullptr && notes.of(-1) == nullptr && notes.of(3) == nullptr && notes.settled() && TestLog::lines.empty());
    std::vector<Note> all;
    for (int p = 0; p < kProfiles; p++) {
        notes.put(all.emplace_back(note_of(p, u64(p) + 10)), true);
        CHECK(read_back(path) == all);
    }
    // A new one takes the place of the old one of its profile.
    all[1] = note_of(1, 99);
    all[1].stage = 4;
    notes.put(all[1], true);
    CHECK(read_back(path) == all && *notes.of(1) == all[1]);
    notes.forget(0, true);
    notes.forget(0, true);
    all.erase(all.begin());
    CHECK(read_back(path) == all && notes.of(0) == nullptr);
    notes.forget(1, true);
    notes.forget(2, true);
    CHECK(read_back(path).empty());
    CHECK_EQ(TestLog::count("cannot"), 0);  // an empty file is a good one
}

/// What a feature wants to find again stands beside the note and lives longer: as long as the profile.
TEST(Notes_WhatIsKeptForAProfile) {
    TestLog log;
    TestFolder folder("notes-kept");
    const std::string path = folder / "coop-runs.bin";
    const auto kept = [&](int profile) {
        Notes notes;
        notes.load(path);
        return *notes.kept(profile);
    };
    Notes notes;
    notes.load(path);
    CHECK(notes.kept(-1) == nullptr && notes.kept(kProfiles) == nullptr && notes.kept(0)->empty());
    notes.put(note_of(1, 5), true);
    notes.keep(1, {1, 2, 3}, true);
    notes.keep(2, {4}, false);
    CHECK(!notes.settled());
    notes.settle();
    CHECK(notes.settled() && kept(0).empty() && kept(1) == std::vector<u8>({1, 2, 3}) && kept(2) == std::vector<u8>({4}));
    notes.forget(1, true);
    CHECK(kept(1).size() == 3 && read_back(path).empty() && TestLog::count("cannot be read") == 0);
    files::remove(path);
    notes.keep(1, {1, 2, 3}, true);
    notes.keep(-1, {1}, true);
    notes.keep(0, std::vector<u8>(Notes::kMostKept + 1), true);
    CHECK(!files::exists(path) && notes.kept(0)->empty());  // nothing new in any of them
    notes.put(note_of(1, 6), true);
    notes.forget_profile(1, true);
    CHECK(kept(1).empty() && kept(2).size() == 1 && read_back(path).empty());
    write_all(path, std::string(60, 'x'));
    CHECK(kept(2).empty() && TestLog::count("cannot be read") == 1);
}

TEST(Notes_HalfAFileIsNone) {
    TestLog log;
    TestFolder folder("notes-damaged");
    const std::string path = folder / "coop-runs.bin";
    const std::vector<u8> good = encode({note_of(0, 5), note_of(2, 6)}, {std::vector<u8>{9, 9}});
    CHECK_EQ(decode_notes(good).size(), size_t(2));
    for (size_t i = 0; i < good.size(); i++) {
        CHECK_MSG(decode_notes(Bytes(good).first(i)).empty(), "cut at %zu", i);
        for (const u8 change : {u8(0x01), u8(0x80), u8(0xFF)}) {
            std::vector<u8> bad = good;
            bad[i] ^= change;
            CHECK_MSG(decode_notes(bad).empty(), "byte %zu", i);
        }
    }
    std::vector<u8> longer = good;
    longer.push_back(0);
    CHECK(decode_notes(longer).empty());

    write_all(path, std::string(good.begin(), good.begin() + 40));
    Notes notes;
    notes.load(path);
    CHECK(notes.of(0) == nullptr && TestLog::count("cannot be read") == 1);
    notes.put(note_of(0, 7), true);  // and it is good again
    CHECK_EQ(read_back(path).size(), size_t(1));

    // What makes no sense is no note, however well it is written.
    for (int what = 0; what < 5; what++) {
        std::vector<Note> odd = {note_of(0, 5), note_of(1, 6)};
        if (what == 0) odd[0].run = 0;
        if (what == 1) odd[0].profile = 3;
        if (what == 2) odd[0].players = 5;
        if (what == 3) odd[0].players = 0;
        if (what == 4) odd[1].profile = 0;
        CHECK_MSG(decode_notes(encode(odd)).empty(), "%d", what);
    }
}

TEST(Notes_OnlyNewsIsWritten) {
    TestLog log;
    TestFolder folder("notes-news");
    const std::string path = folder / "coop-runs.bin";
    Notes notes;
    notes.load(path);
    Note n = note_of(0, 5);
    notes.put(n, true);
    files::remove(path);
    n.when += 60;
    notes.put(n, true);
    CHECK(!files::exists(path));  // the hour alone is none
    n.stage++;
    notes.put(n, true);
    CHECK(files::exists(path) && read_back(path)[0].when == n.when);
}

/// While he looks at a level nothing waits for the disk; that comes with the next moment in which he sees nothing.
TEST(Notes_SettledInTheDark) {
    TestLog log;
    TestFolder folder("notes-dark");
    const std::string path = folder / "coop-runs.bin";
    Notes notes;
    notes.load(path);
    notes.put(note_of(0, 5), false);
    CHECK(!notes.settled() && read_back(path).size() == 1);  // but a crash of the game loses nothing
    notes.settle();
    CHECK(notes.settled());
    notes.forget(0, false);
    CHECK(!notes.settled() && read_back(path).empty());
    notes.settle();
    CHECK(notes.settled());
}

TEST(Notes_FullDisk) {
    TestLog log;
    TestFolder folder("notes-full");
    const std::string path = folder / "no/coop-runs.bin";
    Notes notes;
    notes.load(path);
    notes.put(note_of(0, 5), true);
    CHECK(notes.of(0) && !notes.settled() && !files::exists(path) && TestLog::count("cannot be noted") == 1);
    files::make_folder(folder / "no");
    notes.settle();
    CHECK(notes.settled() && read_back(path).size() == 1);
    // It is not tried again in every frame.
    files::remove(folder / "no");
    notes.put(note_of(0, 6), true);
    notes.settle();
    files::make_folder(folder / "no");
    notes.settle();
    CHECK(!files::exists(path) && !notes.settled());
    notes.put(note_of(0, 7), true);
    CHECK(read_back(path).size() == 1 && read_back(path)[0].run == 7);
}

TEST(Notes_MoreThanThereIsRoomFor) {
    TestLog log;
    TestFolder folder("notes-much");
    const std::string path = folder / "coop-runs.bin";
    Notes notes;
    notes.load(path);
    Note n = note_of(0, 5);
    n.names = {"a", "b", "c", "d", "e"};
    n.about = {"1", "2"};
    n.shapes = {letters::Shapes::Korea};
    n.addresses.clear();
    for (u32 i = 1; i < 12; i++) n.addresses.push_back({i, u16(i)});
    n.world.assign(100'000, 1);
    n.place = std::string(500, 'x');
    notes.put(n, true);
    const std::vector<Note> back = read_back(path);
    REQUIRE(back.size() == 1);
    CHECK((back[0].names == std::vector<std::string>{"a", "b", "c"}) && (back[0].about == std::vector<std::string>{"1", "2", ""}));
    CHECK((back[0].shapes == std::vector<letters::Shapes>{letters::Shapes::Korea, letters::Shapes::Unsaid, letters::Shapes::Unsaid}));
    CHECK(back[0].addresses.size() == 6 && back[0].addresses[0].address == 1 && back[0].world.empty() && back[0].run == 5);
}
