#include "mod/notes.hpp"

#include <algorithm>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "mod/files.hpp"

namespace coop::mod {

namespace {

constexpr u32 kMagic = 0x4E525043;  // "CPRN"
constexpr u8 kFormat = 4;
constexpr size_t kHead = 4 + 1 + 8;
constexpr size_t kMostFile = 256 * 1024, kMostWorld = 64 * 1024, kMostText = 200, kMostAbout = 1024;
constexpr u8 kMostPlayers = 4;

void put(Writer& w, const Note& n) {
    w.u64(n.run);
    w.u8(n.profile);
    w.bools(n.hosted);
    w.u8(n.players);
    w.zigzag(n.biome);
    w.zigzag(n.stage);
    w.u64(u64(n.when));
    w.str(n.place, kMostText);
    w.varint(n.names.size());
    for (size_t i = 0; i < n.names.size(); i++) {
        w.str(n.names[i], kMostText);
        w.str(i < n.about.size() ? n.about[i] : std::string(), kMostAbout);
        w.u8(u8(COOP_MUT("the_note_has_only_the_name") ? letters::Shapes::Unsaid : n.called(i).shapes));
    }
    w.varint(n.addresses.size());
    for (const net::Endpoint& e : n.addresses) w.u32(e.address), w.u16(e.port);
    w.blob(n.world, kMostWorld);
}

Note get(Reader& r) {
    Note n;
    n.run = r.u64();
    n.profile = r.u8();
    r.bools(n.hosted);
    n.players = r.u8();
    n.biome = i32(r.zigzag());
    n.stage = i32(r.zigzag());
    n.when = i64(r.u64());
    n.place = r.str(kMostText);
    for (size_t left = r.count(Notes::kMostNames); left > 0 && r.ok(); left--) {
        n.names.emplace_back(r.str(kMostText));
        n.about.emplace_back(r.str(kMostAbout));
        n.shapes.push_back(letters::shapes_from(r.u8()));
    }
    for (size_t left = r.count(Notes::kMostAddresses); left > 0 && r.ok(); left--) {
        const u32 address = r.u32();
        n.addresses.push_back({address, r.u16()});
    }
    const Bytes world = r.blob(kMostWorld);
    n.world.assign(world.begin(), world.end());
    if (n.run == 0 || n.profile >= kProfiles || n.players < 1 || n.players > kMostPlayers) r.fail();
    return n;
}

u64 hash_of(Bytes bytes) { return Digest().add(bytes).value(); }

/// False: it is damaged, or of another format, and says nothing.
bool read(Bytes bytes, std::vector<Note>& notes, Kept& kept) {
    Reader r(bytes);
    if (r.u32() != kMagic || r.u8() != kFormat) return false;
    const u64 hash = r.u64();
    if (!r.ok() || (hash != hash_of(bytes.subspan(kHead)) && !COOP_MUT("a_damaged_note_counts"))) return false;
    bool taken[kProfiles] = {};
    for (size_t left = r.count(kProfiles); left > 0 && r.ok(); left--) {
        Note n = get(r);
        if (!r.ok()) break;
        if (std::exchange(taken[n.profile], true)) r.fail();
        notes.push_back(std::move(n));
    }
    for (std::vector<u8>& one : kept) {
        const Bytes his = r.blob(Notes::kMostKept);
        one.assign(his.begin(), his.end());
    }
    if (r.done()) return true;
    notes.clear();
    kept = {};
    return false;
}

}  // namespace

bool Note::is_with(std::string_view name) const { return std::find(names.begin(), names.end(), name) != names.end(); }

std::vector<u8> encode(const std::vector<Note>& notes, const Kept& kept) {
    std::vector<u8> body;
    Writer b(body);
    b.varint(notes.size());
    for (const Note& n : notes) put(b, n);
    for (const std::vector<u8>& one : kept) b.blob(one, Notes::kMostKept);
    std::vector<u8> out;
    Writer w(out);
    w.u32(kMagic);
    w.u8(kFormat);
    w.u64(hash_of(body));
    w.raw(body);
    return out;
}

std::vector<Note> decode_notes(Bytes bytes, Kept* kept) {
    std::vector<Note> notes;
    Kept all;
    read(bytes, notes, all);
    if (kept) *kept = std::move(all);
    return notes;
}

void Notes::load(const std::string& path) {
    path_ = path;
    notes_.clear();
    kept_ = {};
    file_ = File::Settled;
    std::string content;
    const files::Read result = files::read(path, content, kMostFile);
    if (result == files::Read::Missing) return;
    if (!read({reinterpret_cast<const u8*>(content.data()), content.size()}, notes_, kept_) || result != files::Read::Ok) COOP_WARN("notes: what stands there about runs played together cannot be read");
}

const Note* Notes::of(int profile) const {
    for (const Note& n : notes_)
        if (n.profile == profile || COOP_MUT("another_profile_counts")) return &n;
    return nullptr;
}

bool Notes::hosted() const {
    return std::any_of(notes_.begin(), notes_.end(), [](const Note& n) { return n.hosted || COOP_MUT("awake_for_the_run_of_another"); });
}

void Notes::put(Note note, bool unseen) {
    if (note.names.size() > kMostNames) note.names.resize(kMostNames);
    note.about.resize(note.names.size());
    note.shapes.resize(note.names.size());
    if (note.addresses.size() > kMostAddresses) note.addresses.resize(kMostAddresses);
    if (note.world.size() > kMostWorld) note.world.clear();
    const auto old = std::find_if(notes_.begin(), notes_.end(), [&](const Note& n) { return n.profile == note.profile; });
    if (old == notes_.end()) {
        notes_.push_back(std::move(note));
    } else {
        // The hour alone is nothing new.
        const i64 when = std::exchange(old->when, note.when);
        if (*old == note && !COOP_MUT("the_hour_is_news")) return void(old->when = when);
        *old = std::move(note);
    }
    write(unseen);
}

void Notes::forget(int profile, bool unseen) {
    if (std::erase_if(notes_, [&](const Note& n) { return n.profile == profile; }) > 0) write(unseen);
}

void Notes::keep(int profile, std::vector<u8> bytes, bool unseen) {
    if (kept(profile) == nullptr || bytes.size() > kMostKept || bytes == *kept(profile)) return;
    kept_[size_t(profile)] = std::move(bytes);
    write(unseen);
}

void Notes::forget_profile(int profile, bool unseen) {
    if (kept(profile) && !COOP_MUT("a_deleted_profile_has_been_there")) keep(profile, {}, unseen);
    forget(profile, unseen);
}

void Notes::settle() {
    if (file_ == File::Behind) {
        write(true);
        if (file_ == File::Behind) file_ = File::GivenUp;
    } else if (file_ == File::Written) {
        file_ = files::settle(path_) ? File::Settled : File::Behind;
    }
}

void Notes::write(bool unseen) {
    const std::vector<u8> bytes = encode(notes_, kept_);
    const bool settled = unseen || COOP_MUT("writes_while_he_looks");
    if (files::write(path_, {reinterpret_cast<const char*>(bytes.data()), bytes.size()}, settled)) {
        file_ = settled ? File::Settled : File::Written;
        return;
    }
    if (file_ != File::Behind) COOP_WARN("notes: the run cannot be noted: %s", path_.c_str());
    file_ = File::Behind;
}

}  // namespace coop::mod
