// coop.cfg in the folder of the mod: one "key=value" per line. What the player changes in the panel is
// written back at once; everything else in the file stays as it is: comments, unknown keys, the order.
#pragma once

#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/types.hpp"

namespace coop::mod {

namespace key {
inline constexpr const char* kName = "name";          // shown to the others. Without it: "Player" and a number
/// japan, korea, china, taiwan, hongkong: whose shapes the Chinese signs in that name have. Without it what else stands in the name decides.
inline constexpr const char* kNameShapes = "name_shapes";
inline constexpr const char* kPort = "port";          // of a game that is hosted here. 47777
inline constexpr const char* kLastHost = "last_host";  // the last address that was asked
inline constexpr const char* kRecent = "recent";      // hosts in whose games the player has been (recent.hpp)
inline constexpr const char* kOwnBody = "own_body";   // on, off: does the player see his own body? on
inline constexpr const char* kFriendlyFire = "friendly_fire";  // on, off: in the games that he hosts, can players hurt each other? on
inline constexpr const char* kRespawns = "respawns";  // none, strict, relaxed: in the games that he hosts, how does a dead player come back? relaxed
inline constexpr const char* kAlone = "alone";        // on, off: does the mod do anything while he plays alone? on
inline constexpr const char* kScoreNote = "score_note";  // on, off: is he told before he goes in when a score will not count? on
inline constexpr const char* kStreamer = "streamer";  // on, off: does the panel hide every address? off
inline constexpr const char* kLog = "log";            // info, debug. info
inline constexpr const char* kOff = "off";            // features to leave off, with commas between them
// Not in coop.cfg, which people hand on, but in coop-install.cfg in the folder of the app (mod.cpp), beside the book of the
// scores (score_book.hpp).
inline constexpr const char* kInstall = "install";    // random number by which a host recognises a player who comes back
}  // namespace key

class Settings {
public:
    using Changes = std::initializer_list<std::pair<std::string_view, std::string_view>>;

    /// A file that is not there gives the defaults and is made at the first change. One that cannot be
    /// read as a whole gives the defaults too, and is never written.
    void load(const std::string& path);
    /// False: something is there, and nobody knows what it says.
    bool readable() const { return writable_; }

    /// The value, without blanks around it; `otherwise` when there is none or it makes no sense.
    std::string text(std::string_view key, std::string_view otherwise = {}) const;
    std::string word(std::string_view key) const;  // in small letters
    bool flag(std::string_view key, bool otherwise) const;
    double number(std::string_view key, double otherwise, double lowest, double highest) const;
    u64 hex(std::string_view key) const;  // 0: none
    std::vector<std::string> list(std::string_view key) const;

    /// Changes one value and writes the file. False: the file could not be written; the value counts until
    /// the game ends, and goes into the file with the next change that can be written.
    bool set(std::string_view key, std::string_view value) { return set(Changes{{key, value}}); }
    /// The same for values that belong together, in one write. An empty one makes no new line.
    bool set(Changes changes);
    bool set_flag(std::string_view key, bool value) { return set(key, value ? "on" : "off"); }

    /// Somebody can have changed the file since the start. set() looks by itself.
    void read_again() { merge({}); }

    /// For the log: what the file looks like, without the values that are nobody's business.
    std::string describe() const;

private:
    struct Line {
        std::string text;   // as it is in the file, without the end of the line
        std::string key;    // lower case; empty: not a "key=value"
        std::string value;
    };
    static Line parse(std::string text);
    void take(std::string_view content);
    void merge(Changes changes);  // into what the file says by now
    void put(const std::string& key, const std::string& value);
    const Line* find(std::string_view key) const;

    std::string path_;
    std::vector<Line> lines_;
    std::map<std::string, std::string> unwritten_;  // changes that the file does not have
    bool windows_ends_ = false;
    bool writable_ = false;
};

/// The settings of this process.
Settings& settings();

}  // namespace coop::mod
