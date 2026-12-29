// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Unity.TextMeshPro/TMP_FontAsset.hpp"
#include "gen/UnityEngine.TextCoreFontEngineModule/FaceInfo.hpp"
#include "gen/UnityEngine.TextCoreFontEngineModule/GlyphRenderMode.hpp"
#include "gen/UnityEngine.TextRenderingModule/Font.hpp"
#include "il2/il2.hpp"

#include "game/letters/glue/shaper.hpp"

#include <algorithm>
#include <span>
#include <string>

#include "game/letters/font_files.hpp"
#include "game/letters/text_data.hpp"

namespace coop::letters {

namespace g = ::game;

namespace {

#define TEXT_ENGINE "UnityEngine.TextCoreTextEngineModule.dll"
#define INTEGER(name, at) {name, at, "System.Int32", nullptr}
#define SWITCH(name, at) {name, at, "System.Boolean", nullptr}
#define CORNER(name, at) {name, at, "UnityEngine.TextCore.Text.TextCoreVertex", &Corner::Layout::slot}

/// What the engine is asked for, as its C# has it: a line of plain text.
struct Settings {
    struct Layout {
        static constexpr il2::Member members[] = {{"fontAsset", 0, "System.IntPtr", nullptr},
                                                  {"textSettings", 8, "System.IntPtr", nullptr},
                                                  {"text", 16, "System.String", nullptr},
                                                  INTEGER("screenWidth", 24),
                                                  INTEGER("screenHeight", 28),
                                                  SWITCH("wordWrapEnabled", 32),
                                                  {"overflow", 36, "UnityEngine.TextCore.TextOverflow", nullptr},
                                                  {"languageDirection", 40, "UnityEngine.TextCore.LanguageDirection", nullptr},
                                                  INTEGER("vertexPadding", 44),
                                                  {"horizontalAlignment", 48, "UnityEngine.TextCore.HorizontalAlignment", nullptr},
                                                  {"verticalAlignment", 52, "UnityEngine.TextCore.VerticalAlignment", nullptr},
                                                  INTEGER("fontSize", 56),
                                                  SWITCH("bestFit", 60),
                                                  INTEGER("maxFontSize", 64),
                                                  INTEGER("minFontSize", 68),
                                                  {"fontStyle", 72, "UnityEngine.TextCore.Text.FontStyles", nullptr},
                                                  {"fontWeight", 76, "UnityEngine.TextCore.Text.TextFontWeight", nullptr},
                                                  {"textSpans", 80, "UnityEngine.TextCore.TextSpan[]", nullptr},
                                                  {"color", 88, "UnityEngine.Color32", nullptr},
                                                  INTEGER("characterSpacing", 92),
                                                  INTEGER("wordSpacing", 96),
                                                  INTEGER("paragraphSpacing", 100),
                                                  {"preProcessFlags", 104, "UnityEngine.TextCore.PreProcessFlags", nullptr},
                                                  {}};
        IL2_CLASS slot = il2::value_slot(il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore", "NativeTextGenerationSettings"), 112, members);
    };
    void* font = nullptr;
    void* others = nullptr;
    il2::Ref<il2::String> text;
    i32 room[2] = {-1, -1};  // as much as it needs
    bool in_lines = false;
    i32 usual[5] = {};       // what does not fit, the direction, the edge, where it stands
    i32 size = 0;
    bool as_it_fits = false;
    i32 sizes[2] = {}, style = 0, weight = 400;
    il2::Ref<il2::Object> parts;
    u32 colour = ~0u;
    i32 more[4] = {};        // between letters, words and paragraphs; what is done to the text before
};
static_assert(sizeof(void*) != 8 || (sizeof(Settings) == 112 && offsetof(Settings, size) == 56 && offsetof(Settings, weight) == 76 && offsetof(Settings, parts) == 80));

/// And what it answers: for each font the signs with their four corners.
struct Answer {
    struct Layout {
        static constexpr il2::Member members[] = {{"m_MeshInfosPtr", 0, "System.IntPtr", nullptr}, INTEGER("meshInfoCount", 8), INTEGER("totalWidth", 12), INTEGER("totalHeight", 16), SWITCH("isElided", 20), {}};
        IL2_CLASS slot = il2::value_slot(il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore.Text", "NativeTextInfo"), 24, members);
    };
    struct Corner {
        struct Layout {
            static constexpr il2::Member members[] = {{"position", 0, "UnityEngine.Vector3", nullptr}, {"color", 12, "UnityEngine.Color32", nullptr}, {"uv0", 16, "UnityEngine.Vector2", nullptr}, {"uv2", 24, "UnityEngine.Vector2", nullptr}, {}};
            IL2_CLASS slot = il2::value_slot(il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore.Text", "TextCoreVertex"), 32, members);
        };
        Vec3 position;
        u32 colour;
        float in_pictures[4];
    };
    struct Sign {
        struct Layout {
            static constexpr il2::Member members[] = {INTEGER("glyphID", 0), CORNER("bottomLeft", 4), CORNER("topLeft", 36), CORNER("topRight", 68), CORNER("bottomRight", 100), {}};
            IL2_CLASS slot = il2::value_slot(il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore.Text", "NativeTextElementInfo"), 132, members);
        };
        i32 number;
        Corner low_left, high_left, high_right, low_right;
    };
    struct OfOneFont {
        struct Layout {
            static constexpr il2::Member members[] = {{"m_TextElementInfosPtr", 0, "System.IntPtr", nullptr}, INTEGER("m_TextElementCount", 8), INTEGER("textAssetId", 12), {}};
            IL2_CLASS slot = il2::value_slot(il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore.Text", "ATGMeshInfo"), 16, members);
        };
        const Sign* signs;
        i32 count, font;
    };
    const OfOneFont* fonts;
    i32 count, width, height;
    bool cut;
};

struct TextLib {
    IL2_CLASS il2_class = il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore.Text", "TextLib");
    IL2_METHOD New = {&il2_class, ".ctor", "System.Byte[]", "System.Void", nullptr, 0};
    IL2_METHOD GenerateText = {&il2_class, "GenerateText", "UnityEngine.TextCore.NativeTextGenerationSettings,System.IntPtr,System.Boolean&", "UnityEngine.TextCore.Text.NativeTextInfo",
                               il2::slots<Settings, Answer, Answer::OfOneFont, Answer::Sign>, 0};
};
struct TextGenerationInfo {
    IL2_CLASS il2_class = il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore.Text", "TextGenerationInfo");
    IL2_METHOD Create = {&il2_class, "Create", "System.Boolean", "System.IntPtr", nullptr, il2::kStatic};
};
struct FontAsset {
    IL2_CLASS il2_class = il2::class_slot(TEXT_ENGINE, "UnityEngine.TextCore.Text", "FontAsset");
    IL2_METHOD Create = {&il2_class, "Create",
                         "UnityEngine.TextCore.FaceInfo,UnityEngine.Font,UnityEngine.Font,System.String,System.Int32,System.IntPtr[],System.IntPtr[],System.IntPtr[],UnityEngine.TextCore.LowLevel.GlyphRenderMode",
                         "System.IntPtr", il2::slots<g::FaceInfo, g::GlyphRenderMode>, il2::kStatic};
};

constexpr float kParts = 64;  // of a point: in these the shaper reckons

/// The shaper itself, and the place for its answers. There is one for the whole game, and whoever is the first to ask for it brings its data along.
struct Library {
    il2::Handle<il2::Object> object;
    void* answers = nullptr;

    Library() {
        const std::vector<u8> data = text_data();
        auto* bytes = il2::new_array<u8>(int(data.size()));
        std::copy(data.begin(), data.end(), bytes->begin());
        object = il2::Handle<il2::Object>(il2::allocate(TextLib::il2_class));
        void* with_data[] = {bytes};
        il2::invoke(TextLib::New, object.get(), with_data);
        bool for_good = true;
        void* how[] = {&for_good};
        answers = il2::invoke_as<void*>(TextGenerationInfo::Create, nullptr, how);
    }
};

}  // namespace

void* open_for_shaping(g::TMP_FontAsset* drawn, const FontFile& file) {
    g::Font* lying = drawn->get_sourceFontFile();  // in the game
    g::FaceInfo face = drawn->get_faceInfo();
    face.m_AscentLine = 0;  // heights are counted from the line
    static i32 last = 0;
    i32 number = --last;
    auto mode = drawn->get_atlasRenderMode();
    auto* no_others = il2::new_array<void*>(0);
    void* arguments[] = {&face, lying, nullptr, lying ? nullptr : il2::new_string(file.path), &number, no_others, no_others, no_others, &mode};
    return il2::invoke_as<void*>(FontAsset::Create, nullptr, arguments);
}

std::optional<Shaped> shape(void* font, float size, std::u32string_view word) {
    static Library& library = *new Library;  // for good: when the process ends the game is gone before it
    Settings settings;
    settings.font = font;
    settings.size = i32(size * kParts);
    std::u16string text;
    for (const char32_t c : word)
        if (c < 0x10000) text += char16_t(c);
        else text += {char16_t(0xD7C0 + (c >> 10)), char16_t(0xDC00 + (c & 0x3FF))};
    settings.text = il2::new_string(text);
    bool known = false;
    void* arguments[] = {&settings, &library.answers, &known};
    const Answer answer = il2::invoke_as<Answer>(TextLib::GenerateText, library.object.get(), arguments);
    Shaped shaped;
    for (const auto& of_one : std::span(answer.fonts, size_t(answer.count)))
        for (const Answer::Sign& s : std::span(of_one.signs, size_t(of_one.count))) {
            if (s.number <= 0) return std::nullopt;
            shaped.signs.push_back({u32(s.number), s.high_left.position.x, -s.high_left.position.y});
        }
    if (shaped.signs.empty()) return std::nullopt;
    shaped.width = float(answer.width) / kParts;
    return shaped;
}

}  // namespace coop::letters
