#include "mod/settings.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <iterator>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "mod/files.hpp"

namespace coop::mod {

namespace {

constexpr size_t kMostBytes = 65536;
constexpr std::string_view kMark = "\xEF\xBB\xBF";  // some editors put it in front of UTF-8

std::string_view trimmed(std::string_view s) {
    constexpr std::string_view blanks = " \t\r\f\v";
    const size_t first = s.find_first_not_of(blanks);
    return first == s.npos ? std::string_view() : s.substr(first, s.find_last_not_of(blanks) - first + 1);
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

/// Where the remark behind a value begins: blanks and '#'.
size_t remark(std::string_view s) {
    auto blank = [&](size_t i) { return s[i] == ' ' || s[i] == '\t'; };
    for (size_t i = 1; i < s.size(); i++) {
        if (s[i] != '#' || !blank(i - 1)) continue;
        while (i > 0 && blank(i - 1)) i--;
        return i;
    }
    return s.size();
}

/// As it will be read again.
std::string clean(std::string_view value) {
    std::string out(value);
    for (char& c : out)
        if (u8(c) < 0x20) c = ' ';
    return std::string(trimmed(std::string_view(out).substr(0, remark(out))));
}

}  // namespace

Settings::Line Settings::parse(std::string text) {
    Line line;
    line.text = std::move(text);
    std::string_view all = line.text;
    if (all.starts_with(kMark)) all.remove_prefix(kMark.size());
    all = trimmed(all);
    const size_t equals = all.find('=');
    if (all.empty() || all[0] == '#' || all[0] == ';' || equals == all.npos) return line;
    line.key = lower(trimmed(all.substr(0, equals)));
    line.value = clean(all.substr(equals + 1));
    return line;
}

void Settings::take(std::string_view content) {
    lines_.clear();
    windows_ends_ = content.find("\r\n") != content.npos;
    while (!content.empty()) {
        const size_t end = content.find('\n');
        std::string_view line = content.substr(0, end);
        if (line.ends_with('\r')) line.remove_suffix(1);
        lines_.push_back(parse(std::string(line)));
        content.remove_prefix(end == content.npos ? content.size() : end + 1);
    }
}

void Settings::load(const std::string& path) {
    path_ = path;
    std::string content;
    const files::Read result = files::read(path, content, kMostBytes);
    writable_ = result != files::Read::Failed;
    unwritten_.clear();
    take(content);
}

const Settings::Line* Settings::find(std::string_view key) const {
    for (size_t i = lines_.size(); i-- > 0;)  // the last one counts
        if (lines_[i].key == key) return &lines_[i];
    return nullptr;
}

std::string Settings::text(std::string_view key, std::string_view otherwise) const {
    const Line* line = find(key);
    return line && !line->value.empty() ? line->value : std::string(otherwise);
}

std::string Settings::word(std::string_view key) const { return lower(text(key)); }

bool Settings::flag(std::string_view key, bool otherwise) const {
    const std::string value = word(key);
    if (value == "on" || value == "1" || value == "yes" || value == "true") return true;
    if (value == "off" || value == "0" || value == "no" || value == "false") return false;
    return otherwise;
}

double Settings::number(std::string_view key, double otherwise, double lowest, double highest) const {
    const std::string value = text(key);
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    const bool whole = !value.empty() && *end == '\0';
    return whole && number >= lowest && number <= highest ? number : otherwise;
}

u64 Settings::hex(std::string_view key) const {
    const std::string value = text(key);
    u64 number = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number, 16);
    return error == std::errc() && end == value.data() + value.size() ? number : 0;
}

std::vector<std::string> Settings::list(std::string_view key) const {
    std::vector<std::string> out;
    const std::string all = lower(text(key));
    std::string_view rest = all;
    while (!rest.empty()) {
        const size_t comma = rest.find(',');
        if (const std::string_view entry = trimmed(rest.substr(0, comma)); !entry.empty()) out.emplace_back(entry);
        rest.remove_prefix(comma == rest.npos ? rest.size() : comma + 1);
    }
    return out;
}

void Settings::put(const std::string& key, const std::string& value) {
    Line* line = const_cast<Line*>(find(key));
    if (line == nullptr) {
        if (value.empty()) return;
        lines_.push_back({key + "=" + value, key, value});
        return;
    }
    const std::string_view old = line->text;
    const size_t behind = old.find('=') + 1;
    const std::string left(old.substr(0, behind)), right(old.substr(behind + remark(old.substr(behind))));
    *line = {left + value + right, key, value};
}

void Settings::merge(Changes changes) {
    if (std::string content; writable_ && !path_.empty() && files::read(path_, content, kMostBytes) == files::Read::Ok) take(content);
    if (COOP_MUT("what_is_not_written_is_forgotten")) unwritten_.clear();
    for (const auto& [name, wanted] : changes) unwritten_.insert_or_assign(lower(trimmed(name)), clean(wanted));
    for (const auto& [name, wanted] : unwritten_) put(name, wanted);
}

bool Settings::set(Changes changes) {
    merge(changes);

    if (!writable_ || path_.empty()) return false;
    std::string content;
    for (const Line& l : lines_) {
        if (COOP_MUT("settings_lose_remarks") && l.key.empty()) continue;
        content += l.text;
        content += windows_ends_ ? "\r\n" : "\n";
    }
    if (!files::write(path_, content)) return false;
    unwritten_.clear();
    return true;
}

namespace {

/// One that a setting can have, or a number.
bool is_a_word_of_ours(const std::string& value) {
    constexpr std::string_view kWords[] = {"on", "off", "yes", "no", "true", "false", "none", "strict", "relaxed", "info", "debug", "verbose", "logcat"};
    std::string_view rest = value;
    while (!rest.empty()) {
        const size_t comma = rest.find(',');
        const std::string word = lower(trimmed(rest.substr(0, comma)));
        const bool number = !word.empty() && word.size() <= 5 && word.find_first_not_of("0123456789") == word.npos;
        if (!word.empty() && !number && std::find(std::begin(kWords), std::end(kWords), word) == std::end(kWords)) return false;
        rest.remove_prefix(comma == rest.npos ? rest.size() : comma + 1);
    }
    return true;
}

}  // namespace

std::string Settings::describe() const {
    if (lines_.empty()) return writable_ ? "no file, defaults" : "the file cannot be read, defaults";
    std::string known;
    int unknown = 0;
    for (const Line& line : lines_) {
        if (line.key.empty() || find(line.key) != &line) continue;
        const bool is_private = line.key == key::kName || line.key == key::kNameShapes || line.key == key::kLastHost || line.key == key::kInstall ||
                                (line.key == key::kRecent && !COOP_MUT("friends_are_in_the_log"));
        const char* const others[] = {key::kPort, key::kOwnBody, key::kFriendlyFire, key::kRespawns, key::kAlone, key::kScoreNote, key::kStreamer, key::kLog, key::kOff};
        const bool is_known = is_private || std::find(std::begin(others), std::end(others), line.key) != std::end(others);
        // What he has written there himself can be anything: it is only counted.
        if (!is_known && !COOP_MUT("unknown_lines_are_quoted")) {
            unknown++;
            continue;
        }
        if (!known.empty()) known += ", ";
        known += line.key;
        if (!is_private) known += " " + (is_a_word_of_ours(line.value) ? line.value : line.key == key::kOff ? std::to_string(list(key::kOff).size()) + " parts" : "with a value that it cannot have");
    }
    return known + (unknown == 0 ? "" : (known.empty() ? "" : "; ") + std::to_string(unknown) + " lines that are not known here");
}

Settings& settings() {
    static Settings all;
    return all;
}

}  // namespace coop::mod
