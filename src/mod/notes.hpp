// The runs that were played together and can go on: one note for each profile of the game, on every machine, in a file
// of its own (docs/SCENES.md, 9). What a player carries is not in it; that is in his own save. Beside the note stands what a feature
// wants to find again about the profile as long as that lives.
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "base/bytes.hpp"
#include "base/letters.hpp"
#include "base/types.hpp"
#include "net/endpoint.hpp"

namespace coop::mod {

inline constexpr int kProfiles = 3;  // of the game

struct Note {
    u64 run = 0;               // scene::run_key(): the same on every machine and after every start
    u8 profile = 0;            // a note counts in its own only
    bool hosted = false;       // by my player
    u8 players = 1;            // the level that comes is for so many …
    i32 biome = 0, stage = 0;  // … and it is this one. Here too, because `world` can be one that a later version cannot read
    i64 when = 0;              // seconds since 1970, only to be shown
    std::string place;         // what the game calls that level
    std::vector<std::string> names;        // a guest's: the host. A host's: who was with him, the last ones first
    std::vector<std::string> about;        // a host's, one for each of names: what he had said about himself last. The features read it
    std::vector<letters::Shapes> shapes;   // one for each of names: of the Chinese signs in it
    std::vector<net::Endpoint> addresses;  // a guest's: where the host may be, the one that has worked first
    std::vector<u8> world;     // scene::encode(): that level, as somebody goes to it who has the run from here

    bool is_with(std::string_view name) const;
    /// One of names, to be shown or handed on.
    letters::Name called(size_t i) const { return {names[i], i < shapes.size() ? shapes[i] : letters::Shapes::Unsaid}; }
    friend bool operator==(const Note&, const Note&) = default;
};

/// For each profile, in bytes that only the feature reads which has written them.
using Kept = std::array<std::vector<u8>, size_t(kProfiles)>;

class Notes {
public:
    static constexpr size_t kMostNames = 3, kMostAddresses = 6, kMostKept = 1024;

    /// A file that is damaged, or of another format, is as good as none.
    void load(const std::string& path);

    /// Null: none.
    const Note* of(int profile) const;
    /// A run that my player has hosted can go on, in whatever profile.
    bool hosted() const;
    /// It takes the place of the one that its profile has. Written when it says something new. `unseen`: nobody sees anything at this
    /// moment, so the file may be brought to the disk at once, which takes a while; else settle() has to do it.
    void put(Note note, bool unseen);
    void forget(int profile, bool unseen);
    /// Null: there is no such profile. Empty: nothing.
    const std::vector<u8>* kept(int profile) const { return profile >= 0 && profile < kProfiles ? &kept_[size_t(profile)] : nullptr; }
    void keep(int profile, std::vector<u8> bytes, bool unseen);
    /// It is gone, and with it everything that stands here about it.
    void forget_profile(int profile, bool unseen);
    /// Every frame in which nobody sees anything: what has not reached the disk does so now.
    void settle();
    /// Everything that is known here is on the disk.
    bool settled() const { return file_ == File::Settled; }

private:
    void write(bool unseen);

    std::string path_;
    std::vector<Note> notes_;
    Kept kept_;
    enum class File : u8 {
        Settled,  // on the disk
        Written,  // the system has it
        Behind,   // it does not have the newest word
        GivenUp,  // … and will not get it before there is a newer one
    } file_ = File::Settled;
};

/// For tests, and for the size of it.
std::vector<u8> encode(const std::vector<Note>& notes, const Kept& kept = {});
/// Nothing when anything in it makes no sense.
std::vector<Note> decode_notes(Bytes bytes, Kept* kept = nullptr);

}  // namespace coop::mod
