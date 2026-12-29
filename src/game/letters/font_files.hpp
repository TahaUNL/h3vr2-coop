// The font files of the system: which of them has a letter. Every Android has some for all scripts, but not everywhere the same ones, so they are asked and
// not known. Only the list of letters in each file is read, mostly a few hundred bytes; the font itself is opened by the engine.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/letters.hpp"
#include "base/types.hpp"

namespace coop::letters {

struct FontFile {
    std::string path;
    int face = 0;      // one file can hold several fonts
    int pictures = 0;  // so many points high, in colour, instead of outlines

    bool operator==(const FontFile&) const = default;
};

class FontFiles {
public:
    explicit FontFiles(std::string folder) : folder_(std::move(folder)) {}

    /// The best one that has all of them. `of_china`: for signs of Japan, Korea and China whose they are to be (which_of_china). It is a font of the file that has those of all of them, or the
    /// file of that country, where each has its own.
    std::optional<FontFile> with(std::u32string_view letters, int of_china = 0);
    /// The first question opens all files. After that a letter that none of them has costs next to nothing.
    bool looked() const { return looked_; }
    /// How many there are. 0 before the first question.
    size_t size() const { return fonts_.size(); }
    /// How many files the questions have opened, but for the first look.
    int opened() const { return opened_; }

private:
    struct Font {
        FontFile file;
        std::string name;  // without folder
        int faces = 1;     // in this file
        int rank = 0;      // the plain ones first
        u32 list = 0;      // where its letters stand in the file
        u16 format = 0;
        std::vector<u16> parts;  // of Unicode in which it has letters, 128 in each
    };
    std::string folder_;
    bool looked_ = false;
    int opened_ = 0;
    std::vector<Font> fonts_;

    void look();
};

/// The same sign is not drawn the same way everywhere. What is said about the name decides, else what stands beside it. The fonts in Android's file stand in this
/// order: Japanese, Korean, the short and the long signs of China, those of Hong Kong. Kana of every kind say Japan, hangul Korea and bopomofo Taiwan, whichever stands there first; else it is the mainland.
int which_of_china(std::string_view text, Shapes said = Shapes::Unsaid);

}  // namespace coop::letters
