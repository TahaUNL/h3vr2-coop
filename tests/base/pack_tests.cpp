#include <cstdio>
#include <random>
#include <string>

#include "base/pack.hpp"
#include "testing.hpp"

using namespace coop;

namespace {

Bytes bytes_of(const std::string& s) { return {reinterpret_cast<const u8*>(s.data()), s.size()}; }

const std::string kWords =
    R"({"Objects":[{"ItemDef":"extref://footlong.base/","Transform":{"Position":[0.0,0.0,0.0],"Rotation":[0.0,0.0,0.0,1.0]},"InstanceSeed":,"Components":[{"Id":"Main","State":{"LoadedRounds":[{"Fired":false}],"PosNrm":0.0,"VelNrm":0.0,"Version":1}}]}],"Affixments":[{"ObjectIndices":[0,1],"IsMultiGrab":false}],"GridSize":[1,1]})";

/// Text like a saved gun with `rounds` rounds.
std::string gun(int rounds, u32 seed) {
    std::mt19937 r(seed);
    auto number = [&] { return std::to_string(double(r()) / 4294967296.0 - 0.5); };
    std::string s = R"({"Objects":[{"ItemDef":"extref://footlong.base/ItemDef/M4A1","Transform":{"Position":[)" + number() + "," + number() + "," + number() +
                    R"(],"Rotation":[0.0,0.0,0.0,1.0]},"InstanceSeed":)" + std::to_string(r()) + R"(,"Components":[{"Id":"Main","State":{"LoadedRounds":[)";
    for (int i = 0; i < rounds; i++)
        s += std::string(i ? "," : "") + R"({"ItemDef":"extref://footlong.base/ItemDef/Round_556x45mm_FMJ_M855","Fired":false})";
    return s + R"(],"PosNrm":)" + number() + R"(,"VelNrm":0.0,"Version":1}}]}],"Affixments":[],"GridSize":[3,8]})";
}

void round_trip(Bytes data, Bytes dictionary) {
    Packer packer(dictionary);
    std::vector<u8> packed = {1, 2, 3}, back = {9};
    packer.pack(data, packed);
    REQUIRE(packed.size() >= 3 && packed[0] == 1 && packed[2] == 3);
    CHECK_MSG(packed.size() - 3 <= data.size() + data.size() / 255 + 16, "%zu bytes became %zu", data.size(), packed.size() - 3);
    const Bytes small = Bytes(packed).subspan(3);
    REQUIRE(unpack(small, dictionary, data.size(), back));
    REQUIRE(back.size() == data.size() + 1 && back[0] == 9);
    CHECK(std::equal(data.begin(), data.end(), back.begin() + 1));
    if (!data.empty()) CHECK(!unpack(small, dictionary, data.size() - 1, back));
    CHECK_EQ(back.size(), data.size() + 1);
}

}  // namespace

TEST(PackRoundTripsEveryKindOfData) {
    std::mt19937 r(7);
    const Bytes words = bytes_of(kWords);
    for (size_t n : {0, 1, 3, 4, 5, 14, 15, 16, 18, 19, 20, 254, 255, 256, 269, 270, 271, 4000, 70000, 200000}) {
        std::vector<u8> noise(n), same(n, 7), few(n), wave(n);
        for (size_t i = 0; i < n; i++) noise[i] = u8(r()), few[i] = u8(r() % 3), wave[i] = u8(i % 300 < 256 ? i % 300 : 0);
        for (const auto* v : {&noise, &same, &few, &wave}) round_trip(*v, {}), round_trip(*v, words);
    }
    for (int i = 0; i < 300; i++) {
        std::vector<u8> v;  // pieces of noise, repeated pieces, runs
        while (v.size() < size_t(i) * 11) {
            const size_t n = 1 + r() % 40;
            if (v.size() > 50 && r() % 2) {
                const size_t from = r() % (v.size() - 40);
                for (size_t k = 0; k < n; k++) v.push_back(v[from + k]);
            } else {
                for (size_t k = 0; k < n; k++) v.push_back(u8(r() % 5 ? r() : 0));
            }
        }
        round_trip(v, i % 2 ? words : Bytes{});
    }
}

TEST(PackMakesItemStatesSmall) {
    Packer packer(bytes_of(kWords));
    for (int rounds : {0, 1, 30, 100}) {
        const std::string text = gun(rounds, u32(rounds));
        std::vector<u8> packed;
        packer.pack(bytes_of(text), packed);
        std::printf("  %3d rounds: %5zu bytes -> %zu\n", rounds, text.size(), packed.size());
        CHECK_MSG(packed.size() < 170, "%zu bytes", packed.size());
        round_trip(bytes_of(text), bytes_of(kWords));
    }
}

TEST(PackIsTheSameEveryTime) {
    Packer used(bytes_of(kWords));
    std::vector<u8> first, again, fresh;
    used.pack(bytes_of(gun(3, 1)), first);
    for (int i = 0; i < 5; i++) used.pack(bytes_of(gun(i * 7, u32(i))), fresh);
    used.pack(bytes_of(gun(3, 1)), again);
    CHECK(first == again);
}

TEST(UnpackRefusesDamage) {
    const Bytes words = bytes_of(kWords);
    Packer packer(words);
    std::mt19937 r(3);
    int refused = 0, tried = 0;
    for (int i = 0; i < 40; i++) {
        const std::string text = gun(i, u32(i));
        std::vector<u8> packed, out = {5};
        packer.pack(bytes_of(text), packed);
        CHECK(!unpack(packed, {}, text.size(), out));  // without its dictionary
        for (size_t n = 0; n < packed.size(); n++) CHECK(!unpack(Bytes(packed).first(n), words, text.size(), out));
        for (int k = 0; k < 500; k++) {
            std::vector<u8> bad = packed;
            for (u32 hits = 1 + r() % 3; hits; hits--) bad[r() % bad.size()] = u8(r());
            if (bad == packed) continue;
            tried++;
            if (!unpack(bad, words, 100000, out)) refused++;
            else out.resize(1);  // 1 in 65536 passes the check
            CHECK_EQ(out.size(), size_t(1));
        }
        for (int k = 0; k < 500; k++) {
            std::vector<u8> junk(r() % 60);
            for (u8& b : junk) b = u8(r());
            if (unpack(junk, words, 100000, out)) out.resize(1);
        }
        CHECK_EQ(out[0], 5);
    }
    CHECK_MSG(tried - refused <= 5, "%d of %d damaged messages were taken", tried - refused, tried);
}

TEST(UnpackDoesNotReserveWhatAShortMessageCannotFill) {
    std::vector<u8> out;
    const std::vector<u8> bomb = {0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0, 0, 0x10, 1};  // claims 2 GB
    CHECK(!unpack(bomb, {}, size_t(1) << 31, out));
    CHECK(out.capacity() < 1000000);
}
