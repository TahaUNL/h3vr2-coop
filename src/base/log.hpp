// Logging. One line per call, printf style. The mod installs a sink (logcat and a file on the
// headset), tests install their own. Nothing of a person stands in a line: no name, no address, no account id, no token. Players are "player 0", "player 1" …;
// a text that the mod has not written itself goes through plain().
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace coop::log {

enum class Level { Debug, Info, Warn, Error };

using Sink = void (*)(Level, const char* line);
void set_sink(Sink sink);
void set_min_level(Level level);

namespace detail {
extern Level g_min;
}
/// Asked before anything of a line is made: what it says costs nothing when nobody wants it.
inline bool wanted(Level level) { return level >= detail::g_min; }

/// Who has written a text. Us: a sentence for the player, into which somebody has put a name. Others: an exception of the game, above all. What looks like a name there
/// is more often a word of that text.
enum class By { Us, Others };
/// A text for the log that the mod has not written alone: without what set_names() finds, and without paths, addresses and numbers as long as those of accounts.
std::string plain(std::string_view text, By by = By::Others);
/// A name in such a text, and what stands there instead.
struct Found {
    size_t at = 0, size = 0;
    std::string instead;
};
/// Who knows what the players are called: the longest one for each place where one begins, in the order of the places.
using Names = std::vector<Found> (*)(std::string_view text, By by);
void set_names(Names names);

#if defined(__GNUC__) || defined(__clang__)
#define COOP_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define COOP_PRINTF(a, b)
#endif

void write(Level level, const char* format, ...) COOP_PRINTF(2, 3);

}  // namespace coop::log

#define COOP_LOG_LINE(level, ...) (::coop::log::wanted(level) ? ::coop::log::write(level, __VA_ARGS__) : void())
#define COOP_DEBUG(...) COOP_LOG_LINE(::coop::log::Level::Debug, __VA_ARGS__)
#define COOP_INFO(...) COOP_LOG_LINE(::coop::log::Level::Info, __VA_ARGS__)
#define COOP_WARN(...) COOP_LOG_LINE(::coop::log::Level::Warn, __VA_ARGS__)
#define COOP_ERROR(...) COOP_LOG_LINE(::coop::log::Level::Error, __VA_ARGS__)
