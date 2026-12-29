// The file that the engine's shaper wants, read here as ICU reads it. That the engine itself takes it lab/letters shows.
#include <cstring>
#include <string>
#include <vector>

#include "game/letters/text_data.hpp"
#include "testing.hpp"

using namespace coop;

namespace {

struct Reader {
    const std::vector<u8>& all;
    template <class T>
    T at(size_t place) const {
        T value{};
        if (place + sizeof(T) <= all.size()) std::memcpy(&value, &all[place], sizeof(T));
        return value;
    }
    std::string text(size_t place) const { return place < all.size() ? std::string(reinterpret_cast<const char*>(&all[place])) : ""; }
    /// Where the content of a file begins that has a head of its own. 0: it has another format.
    size_t behind_head(size_t place, const char* format) const {
        const bool right = at<u16>(place) == 32 && at<u16>(place + 2) == 0x27DA && place + 32 <= all.size() && std::memcmp(&all[place + 12], format, 4) == 0;
        return right ? place + 32 : 0;
    }
    /// A file by its name.
    size_t find(const std::string& name) const {
        const size_t list = behind_head(0, "CmnD");
        for (u32 i = 0; i < at<u32>(list); i++)
            if (text(list + at<u32>(list + 4 + 8 * i)) == name) return list + at<u32>(list + 8 + 8 * i);
        return 0;
    }
    /// What a table of a bundle of names has under this key.
    u32 in_table(size_t bundle, u32 table, const std::string& key) const {
        const size_t t = bundle + (table & 0x0FFFFFFF) * 4;
        const u16 count = at<u16>(t);
        for (u16 i = 0; i < count; i++)
            if (text(bundle + at<u16>(t + 2 + 2 * i)) == key) return at<u32>(t + (2 + 2 * size_t(count) + 3) / 4 * 4 + 4 * i);
        return 0;
    }
};

}  // namespace

TEST(Data_NothingIsEverBroken) {
    const std::vector<u8> data = letters::text_data();
    const Reader r{data};
    std::string last;
    const size_t list = r.behind_head(0, "CmnD");
    REQUIRE(list != 0);
    for (u32 i = 0; i < r.at<u32>(list); i++) {  // it is searched by halves
        const std::string name = r.text(list + r.at<u32>(list + 4 + 8 * i));
        CHECK_MSG(last < name, "%s before %s", last.c_str(), name.c_str());
        last = name;
    }
    const size_t names = r.behind_head(r.find("icudt73l/brkitr/root.res"), "ResB");
    REQUIRE(names != 0);
    const u32 boundaries = r.in_table(names, r.at<u32>(names), "boundaries");
    for (const char* kind : {"grapheme", "line", "word"}) {
        const u32 file = r.in_table(names, boundaries, kind);
        CHECK_EQ(r.at<i32>(names + file * 4), 6);
        std::string name;
        for (int i = 0; i < 6; i++) name += char(r.at<u16>(names + file * 4 + 4 + 2 * i));
        CHECK_EQ(name, std::string("no.brk"));
    }
    const size_t b = r.behind_head(r.find("icudt73l/brkitr/no.brk"), "Brk ");
    REQUIRE(b != 0);
    CHECK(r.at<u32>(b) == 0xB1A0 && b + r.at<u32>(b + 8) < data.size());
    const size_t kinds = b + r.at<u32>(b + 32), letters = kinds + 16 + 2 * r.at<u16>(kinds + 6);
    for (const u32 table : {r.at<u32>(b + 16), r.at<u32>(b + 24)}) {  // forwards and back
        const size_t rows = b + table + 20;
        const u32 wide = r.at<u32>(b + table + 4);
        u8 row = 1;
        for (const u32 letter : {'a', ' ', '\n', 'b'}) {
            row = r.at<u8>(rows + row * wide + 3 + r.at<u8>(letters + letter));
            CHECK(row != 0);
        }
        CHECK(r.at<u8>(rows + row * wide) == 1 && r.at<u8>(rows + row * wide + 3 + 1) == 0);  // here one may stop, and the end of the text stops it
    }
}
