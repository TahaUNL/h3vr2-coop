// A real item of the game as Capture reads it, every network tick: only functions of the engine that make no garbage,
// and fields. What is null or destroyed at the moment is not there, nothing more.
#pragma once

#include <string>
#include <vector>

#include "game/ghost/capture.hpp"
#include "game/ghost/glue/model.hpp"

namespace il2 {
struct String;
}
namespace game {
struct CyclicBolt_Breech;
struct Flagtachment;
struct InvulnerabilityToggle;
struct LaserAttachment;
struct Magazine;
struct Material;
struct MeshFilter;
struct ReflexSight;
struct RoundDisplay;
struct StoreBox;
struct TMP_Text;
struct TechGrenade;
}  // namespace game

namespace coop::ghost::glue {

class LiveObject final : public LiveItem {
public:
    /// `root`: the root object of this one item. The model and the template must outlive it.
    LiveObject(const Model& model, const Template& t, ::game::GameObject* root);

    /// It is this object, and it lives.
    bool is(const ::game::GameObject* root) const;

    void node(int index, NodeNow& out) override;
    Whereabouts whereabouts(int node) override;
    void renderer(int part, RendererNow& out) override;
    std::string_view text(int part) override;
    void rounds(std::span<RoundState> out) override;
    void stack(int index, StackNow& out) override;
    void seats(int stack, size_t count, std::vector<Pose>& out) override;
    void look(LookState& out) override;

    /// This breech is one of the item and has a spent round in it: at which place of rounds(), and what it is like. Whatever it has it is
    /// about to throw out.
    bool leaves(::game::CyclicBolt_Breech*, int& place, RoundState& round) const;

private:
    struct NodeRef {
        il2::Handle<::game::Transform> transform;
        il2::Handle<::game::GameObject> object;
        const ::game::Transform* above = nullptr;  // where the template has it
        bool always_on = false;
    };
    struct PartRef {
        il2::Handle<::game::Renderer> renderer;
        il2::Handle<::game::MeshFilter> filter;
        il2::Handle<::game::TMP_Text> label;
        il2::Handle<il2::String> said;  // what `text` was made from
        std::string text;
    };
    /// Where the game keeps a round that it shows for itself.
    enum class At : u8 { Chamber, Bolt, HandBolt, Lifter, Clip, Slot };
    struct RoundPlace {
        At at;
        int index = 0;                      // Clip
        il2::Handle<il2::Object> holder;
        il2::Handle<::game::RoundDisplay> display;  // seen last
        il2::Handle<::game::Transform> transform;   // of that
    };

    void find_rounds();
    ::game::RoundDisplay* display_of(const RoundPlace&) const;
    /// The object of a display. Null: it has none (yet).
    static ::game::Transform* transform_of(::game::RoundDisplay*);
    /// Relative to the item, without a way through the world if there is one.
    Pose seen_from_item(::game::Transform*) const;

    const Model& model_;
    const Template& template_;
    il2::Handle<::game::GameObject> object_;
    il2::Handle<::game::Transform> root_;
    std::vector<NodeRef> nodes_;
    std::vector<PartRef> parts_;
    std::vector<RoundPlace> rounds_;
    std::vector<il2::Handle<::game::Magazine>> magazines_;

    il2::Handle<::game::LaserAttachment> laser_;
    il2::Handle<::game::TechGrenade> tech_;
    il2::Handle<::game::ReflexSight> sight_;
    il2::Handle<::game::Flagtachment> flag_;
    il2::Handle<::game::StoreBox> box_;
    il2::Handle<::game::InvulnerabilityToggle> toggle_;
    int flag_number_ = -1;
    std::string flag_name_;
    /// A vector in a material of the item. The engine complains about names that a shader does not know, every time.
    struct Vector {
        const char* name;
        int id = 0;  // of the property. -1: the shader has none
        Vec4 read(::game::Material*);
    };
    Vector reticle_place_{"_ReticlePosSize"}, reticle_edge_{"_SDFData"}, decal_place_{"_DecalMap_ST"};
};

}  // namespace coop::ghost::glue
