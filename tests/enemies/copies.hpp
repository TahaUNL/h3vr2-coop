// The people of a guest: his own game has made them, one for each place where somebody stands whom one can talk to, and moves them by rules of its own.
// The pictures of the host's people borrow them.
#pragma once

#include <memory>
#include <vector>

#include "game/enemies/people.hpp"
#include "shown.hpp"

namespace enemies_test {

struct Machine;

/// One of them.
struct Copy {
    int serial = 0;
    bool exists = true;
    u32 worn = 0;
    u8 burst = 0, cut = 0;
    Body body = Body::InControl;
    double up_at = 0;
    puppet::Links links;
    std::vector<Mark> paint;
    float bleeding = 0;
    int falls = 0, flinches = 0;

    bool rails = false;     // the mod moves him, and his own game does not
    bool lent = false;      // he is somebody's picture
    bool touched = false;   // as the glue notes it
    int taken_over = 0, let_go = 0;
};

/// SosigNPCSpawner.
struct CopyPlace {
    Place like;  // as at the host
    std::unique_ptr<Copy> he;
    std::vector<std::unique_ptr<Copy>> before;  // dead ones that lie there still
    double again_at = -1;                       // the next one comes out of the tube
    int made = 0;

    void make(double);
    bool whole() const;
};

/// The picture of a person: it borrows the copy.
struct ShownCopy final : Shown {
    Copy* copy = nullptr;
    CopyPlace* place = nullptr;
    bool over = false;  // nothing of him is left here
    Body told = Body::InControl;

    ~ShownCopy() override;
    bool lost() override;
    Shows shows() override;
    void show() override;
    void pose(const puppet::Links&, bool jumped) override;
    void take_off(int piece) override;
    void paint(const Mark&, bool fresh) override;
    void wipe() override;
    void bleed(const Wound&) override;
    void burst(int link, float force, bool loud) override;
    void cut(int link, bool loud) override;
    void body(Body, bool loud) override;
    void own_feet() override;
    void stands() override;
    bool link(int, Pose&) override;
    bool renew() override;
    /// He is a picture no more. `feature_off`: that of the pictures.
    void ends(bool feature_off);
    /// What his own game does with him is to be seen as well.
    void look();

private:
    void done();
};

/// The people of one guest.
class Copies {
public:
    explicit Copies(Machine& m) : machine_(m) {}
    bool hub = true;
    std::vector<i32> not_found;  // by seed: in his own game he does not have these
    std::vector<std::unique_ptr<CopyPlace>> places;

    void scene_stands();
    void scene_goes();
    void step(float dt);
    /// After the pictures are gone.
    void session_over();
    std::unique_ptr<EnemyPicture> picture(EntityId, const EnemyInfo&, u32 worn);
    /// Somebody else in his place, in this very moment.
    void exchange(CopyPlace&, Copy* old);
    CopyPlace* place_of(i32 seed);
    CopyPlace* place_of(const Sosig& s) { return place_of(s.info.seed); }
    int exchanged = 0;

private:
    Machine& machine_;
};

}  // namespace enemies_test
