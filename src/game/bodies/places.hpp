// A place for one figure: it is built there, built again when the building fails or the game takes it away, and
// can be handed over when it is needed for something else.
#pragma once

#include "game/bodies/port.hpp"

namespace coop::bodies {

class FigurePlace {
public:
    explicit FigurePlace(Stage& stage) : stage_(stage) {}
    ~FigurePlace() { drop(); }
    FigurePlace(const FigurePlace&) = delete;
    FigurePlace& operator=(const FigurePlace&) = delete;

    struct Wish {
        bool wanted = false;
        Figure::As as = Figure::As::Other;
        rep::PeerId peer = rep::kNoPeer;
        rep::EntityId entity = rep::kNoEntity;
        Outfit outfit = local::Player::no_clothes();
        float urgency = 0;
    };
    /// Once per frame. True: a new figure has just become ready; it has no paint and is not shown.
    bool update(const Wish&, double now);

    /// Null until it is built for the first time.
    Figure* figure() const { return ready_ ? figure_.get() : nullptr; }
    /// Something about it has thrown: away with it, a new one after a pause that grows with every failure.
    void failed(double now);
    /// Hands the figure over. Only when figure() is not null.
    std::unique_ptr<Figure> take();
    void drop();

private:
    void stop_work();
    void start_work(const Wish&);

    Stage& stage_;
    std::unique_ptr<Figure> figure_;
    Outfit outfit_ = local::Player::no_clothes();
    u32 job_ = 0;
    bool finished_ = false;  // the job has done all of it
    bool ready_ = false;
    int failures_ = 0;
    double again_at_ = 0;
};

}  // namespace coop::bodies
