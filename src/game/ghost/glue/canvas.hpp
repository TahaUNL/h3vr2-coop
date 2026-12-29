// A ghost in the scene: plain objects with meshes and materials below one of our own, put together the way the game
// makes its own copies for pockets and mirrors. Meshes and materials are those of the prefab, shared with every real
// item, so that all of them are drawn together. A material of its own has only what the game gives one too.
#pragma once

#include <optional>
#include <vector>

#include "game/ghost/glue/bright.hpp"
#include "game/ghost/glue/model.hpp"
#include "game/ghost/glue/small_assets.hpp"
#include "game/ghost/picture.hpp"

namespace game {
struct LineRenderer;
struct MeshFilter;
struct ParticleSystem;
struct Renderer;
struct TMP_Text;
struct Transform;
}  // namespace game

namespace coop::content {
class Loader;
}

namespace coop::ghost::glue {

class SceneCanvas final : public Canvas {
public:
    explicit SceneCanvas(const content::Loader& loader) : loader_(loader) {}
    ~SceneCanvas();

    /// Before anything is made. Both must outlive it.
    void begin(const Model& model, const Template& t);
    bool begun() const { return model_ != nullptr; }
    /// Its own object. Null when the scene has taken it along.
    ::game::Transform* root() const { return root_.live(); }
    /// Where this part is now, relative to the item.
    const Pose& pose_of(int part) const { return parts_[size_t(part)].pose; }

    /// Once per frame while it is shown: pictures that have arrived, the light of a grenade that counts down.
    void frame(double now);
    /// What is too small to be seen from there is not drawn, and does not cost anything.
    void look_from(Vec3 eyes);
    /// It is in a room that cannot be seen from here: nothing of it is drawn.
    void behind_walls(bool);
    bool behind() const { return behind_; }
    /// Renderers that are switched on.
    int drawn() const;
    /// Of an open bag: what glows there.
    Glow& glow() { return glow_; }

    void make(int part) override;
    void show_part(int part, bool on) override;
    void put_part(int part, const Pose& pose, Vec3 scale) override;
    void set_mesh(int part, u16 candidate) override;
    void set_material(int part, u16 candidate) override;
    void set_blend(int part, float weight) override;
    void set_text(int part, const std::string& text) override;
    void make_round(int spot, const Template& round, bool fired) override;
    void show_round(int spot, bool on) override;
    void put_round(int spot, const Pose& pose) override;
    void set_sight(const Sight& sight) override;
    void set_flag(const std::string& ref_id) override;
    void set_decal(const Decal& decal) override;
    void set_activated(bool) override;
    void set_beam(const Beam* beam) override;
    float reach(const Pose& from, float range) override;
    void show(bool on) override;
    void place(const Pose& world, float scale) override;

private:
    struct PartObject {
        il2::Handle<::game::GameObject> object;  // null: not made, or it cannot be
        il2::Handle<::game::Transform> transform;
        il2::Handle<::game::Renderer> renderer;
        il2::Handle<::game::MeshFilter> filter;
        bool copied = false;
        bool wanted = false, near = true, on = false;
        Pose pose;
        Vec3 scale{1, 1, 1};
        float radius = 0;
    };
    struct RoundObject {
        struct Piece {
            il2::Handle<::game::MeshFilter> filter;
            il2::Handle<::game::Renderer> renderer;
        };
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::Transform> transform;
        std::vector<Piece> pieces;
        int used = 0;
        bool on = false;
    };
    struct OwnMaterial {
        Own kind;
        const void* source;
        il2::Handle<::game::Material> material;
    };
    /// A picture on its way into a material.
    struct Print {
        SmallAssets::Ref picture;
        const char* property = nullptr;
        Own kind = Own::No;
        bool done = true;
    };

    PartObject* object_of(int part);
    void switch_part(PartObject& o);
    ::game::GameObject* copy(const Source& source);
    ::game::Material* own_material(Own kind, ::game::Material* source);
    template <class F>
    void each_own(Own kind, F&& f);
    void print(Print& p);

    const content::Loader& loader_;
    const Model* model_ = nullptr;
    const Template* template_ = nullptr;
    il2::Handle<::game::GameObject> object_;
    il2::Handle<::game::Transform> root_;
    std::vector<PartObject> parts_;
    std::vector<RoundObject> rounds_;
    std::vector<OwnMaterial> own_;
    Print print_;
    bool shown_ = false, behind_ = false;
    Pose pose_;
    float scale_ = 1;

    il2::Handle<::game::ParticleSystem> blink_;
    double blink_until_ = 0, next_blink_ = 0;
    bool blinks_ = false;

    Glow glow_;
};

}  // namespace coop::ghost::glue
