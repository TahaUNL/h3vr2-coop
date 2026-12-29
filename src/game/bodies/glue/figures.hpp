// A figure of a player: a puppet of the game and a pair of hands.
#pragma once

#include <optional>
#include <vector>

#include "game/bodies/glue/hands.hpp"
#include "game/bodies/port.hpp"
#include "il2/guard.hpp"

namespace coop::bodies::glue {

class GameFigure final : public Figure {
public:
    /// `entity`: whose the hits on it are; only the bodies of others belong to somebody. Null: there can be none.
    /// `parts`: where a detail that does not work is booked.
    static std::unique_ptr<Figure> make(As, rep::EntityId entity, Workshop&, Feature& parts);

    bool step() override;
    bool gone() const override;
    void dress(const Outfit&) override;
    void show(bool visible) override;
    void solid(bool on) override;
    void pale(bool) override;
    void pose(const puppet::Links&, const Pose (&wrists)[local::kHands], const local::Fingers (&)[local::kHands], bool late) override;
    void wipe() override;
    void paint(const puppet::Mark&, bool splash) override;
    void bleed(const puppet::Mark&, float rate) override;
    void fall(const puppet::Motions&, float tall) override;
    void burst(int link, float force) override;
    void sever(int link) override;
    std::span<const puppet::Hit> hits() const override;

private:
    GameFigure(std::unique_ptr<puppet::Puppet> body, Feature& parts) : body_(std::move(body)), parts_(parts) {}
    void colour();
    void splash(const puppet::Mark&);
    void dry();

    std::unique_ptr<puppet::Puppet> body_;
    Feature& parts_;
    std::optional<Hands> hands_;
    std::vector<u16> clothes_;
    puppet::Links links_{};
    bool visible_ = false, pale_ = false, late_ = false;
};

}  // namespace coop::bodies::glue
