#include "copies.hpp"

#include <algorithm>

#include "model.hpp"

namespace enemies_test {

namespace {
constexpr double kGetsUp = 1.2;  // SosigBody.BodyUpdate
}

// ---- his own game

void CopyPlace::make(double) {
    if (he) before.push_back(std::move(he));
    he = std::make_unique<Copy>();
    he->serial = ++made;
    he->worn = (1u << like.dress.size()) - 1;
    he->links = standing_at(like.home);
    again_at = -1;
}

bool CopyPlace::whole() const {
    return he && he->exists && he->body == Body::InControl && he->worn == (1u << like.dress.size()) - 1 && !he->burst && !he->cut && he->paint.empty() && he->bleeding == 0 &&
           !he->rails && !he->lent;
}

void Copies::scene_stands() {
    places.clear();
    for (const Place& p : machine_.model->scene.places) {
        if (std::ranges::find(not_found, p.like.seed) != not_found.end()) continue;
        places.push_back(std::make_unique<CopyPlace>());
        places.back()->like = p;
        places.back()->make(machine_.model->now);
    }
}

void Copies::scene_goes() {
    for (auto& [id, picture] : machine_.shown)
        if (picture->info.person) static_cast<ShownCopy*>(picture)->copy = nullptr;
    places.clear();
}

void Copies::step(float dt) {
    const double now = machine_.model->now;
    for (auto& p : places) {
        if (Copy* he = p->he.get(); he && he->exists && !he->rails) {
            if (he->body == Body::InControl) {
                walk_home(he->links, p->like.home, dt);
            } else {
                drop_down(he->links, dt);
                if (he->body == Body::KnockedDown && now >= he->up_at) he->body = Body::InControl;
            }
        }
        // As the game asks for him: dead or gone.
        if (!p->like.comes_back || (p->he && p->he->exists && p->he->body != Body::Dead)) continue;
        if (p->again_at < 0) p->again_at = now + 1;
        else if (now > p->again_at) p->make(now);
    }
}

CopyPlace* Copies::place_of(i32 seed) {
    const auto it = std::ranges::find_if(places, [seed](const auto& p) { return p->like.like.seed == seed; });
    return it == places.end() ? nullptr : it->get();
}

void Copies::exchange(CopyPlace& place, Copy* old) {
    exchanged++;
    if (old != place.he.get()) {  // there is another one already
        std::erase_if(place.before, [old](const auto& one) { return one.get() == old; });
        return;
    }
    if (place.again_at >= 0) {  // or he is in the tube
        place.he.reset();
        return;
    }
    place.make(machine_.model->now);
    place.before.pop_back();
}

void Copies::session_over() {
    for (auto& p : places) {
        while (!p->before.empty() && p->before.back()->touched) exchange(*p, p->before.back().get());
        Copy* he = p->he.get();
        if (!he) continue;
        CHECK_MSG(!he->lent && !he->rails, "somebody is still borrowed when the session is over (%s)", machine_.model->story().c_str());
        // Whom he has killed alone, before anybody told of him or because the host has not found him, stays dead.
        const Borrowed is{.touched = he->touched, .led = he->rails, .dead = he->touched && he->body == Body::Dead, .gone = he->touched && !he->exists};
        if (afterwards(hub, true, is) == Afterwards::Another) exchange(*p, he);
    }
}

std::unique_ptr<EnemyPicture> Copies::picture(EntityId id, const EnemyInfo& info, u32) {
    CopyPlace* place = place_of(info.seed);
    if (!place || !place->he || !place->he->exists || place->he->lent) return nullptr;
    auto p = std::make_unique<ShownCopy>();
    p->machine = &machine_;
    p->id = id;
    p->info = info;
    p->copy = place->he.get();
    p->place = place;
    p->copy->lent = true;
    p->look();
    machine_.shown[id] = p.get();
    return p;
}

// ---- his picture

void ShownCopy::look() {
    if (!copy) return;
    // What he wears by the list that the host has sent: one can have lost something before he was told.
    worn = 0;
    for (size_t i = 0; i < info.clothes.size(); i++)
        for (size_t k = 0; k < place->like.dress.size(); k++)
            if (place->like.dress[k].item == info.clothes[i] && (copy->worn >> k & 1)) worn |= 1u << i;
    burst_links = copy->burst, cut_joints = copy->cut;
    links = copy->links;
    state = copy->body;
    posed = true;
}

ShownCopy::~ShownCopy() { ends(false); }

void ShownCopy::ends(bool feature_off) {
    if (!copy) return;
    const bool was_led = copy->rails;
    Copy* he = std::exchange(copy, nullptr);
    he->lent = false;
    over = true;
    switch (afterwards(machine->people.hub, feature_off, {.touched = he->touched, .led = was_led, .dead = he->body == Body::Dead, .gone = !he->exists})) {
        case Afterwards::Another: machine->people.exchange(*place, he); break;
        case Afterwards::GoesOn:
            he->rails = false;
            he->let_go++;
            if (he->body == Body::KnockedDown) he->up_at = 0;
            break;
        case Afterwards::AsHeIs: he->rails = false; break;
    }
}

bool ShownCopy::lost() { return copy && !copy->exists && !over; }
EnemyPicture::Shows ShownCopy::shows() { return look(), Shows{worn, 0, burst_links, cut_joints, state}; }

void ShownCopy::done() {
    machine->maybe_throw();
    if (copy) copy->touched = true;
}

void ShownCopy::pose(const puppet::Links& l, bool jumped) {
    machine->maybe_throw();
    if (over) return;
    for (const Pose& p : l) CHECK(finite(p));
    if (!copy->rails) {
        copy->taken_over++;
        if (told == Body::KnockedDown && copy->body == Body::InControl) state = copy->body = told;
    } else {
        jumps += jumped;
    }
    copy->rails = copy->touched = true;
    links = copy->links = l;
}

void ShownCopy::show() {
    visible = true;
    // What the host's had lost before anybody was told of him.
    for (size_t k = 0; copy && k < place->like.dress.size(); k++)
        if (std::ranges::find(info.clothes, place->like.dress[k].item) == info.clothes.end()) copy->worn &= ~(1u << k);
}

void ShownCopy::take_off(int piece) {
    if (over) return;
    done();
    // With a link that bursts goes everything on it, and only later comes the word of what was on it.
    bool burst = false;
    for (const Piece& one : place->like.dress) burst |= one.item == info.clothes[size_t(piece)] && (burst_links >> one.link & 1);
    CHECK_MSG((worn >> piece & 1) || burst, "piece %d taken off twice (%s)", piece, machine->model->story().c_str());
    for (size_t k = 0; k < place->like.dress.size(); k++)
        if (place->like.dress[k].item == info.clothes[size_t(piece)]) copy->worn &= ~(1u << k);
    worn &= ~(1u << piece);
}

void ShownCopy::paint(const Mark& m, bool fresh) {
    if (over) return;
    done();
    paint_on.push_back(m), copy->paint.push_back(m);
    copy->flinches += fresh && !copy->rails;
}
void ShownCopy::wipe() {
    if (over) return;
    Shown::wipe();
    copy->paint.clear();
}
void ShownCopy::bleed(const Wound& w) {
    if (over) return;
    done();
    Shown::bleed(w);
    copy->bleeding = w.rate;
}

void ShownCopy::burst(int link, float, bool loud) {
    if (over) return;
    done();
    CHECK_MSG(++bursts[link] == 1, "link %d of somebody burst twice (%s)", link, machine->model->story().c_str());
    for (size_t k = 0; k < place->like.dress.size(); k++)
        if (place->like.dress[k].link == link) copy->worn &= ~(1u << k);
    for (size_t i = 0; i < info.clothes.size(); i++)
        for (const Piece& piece : place->like.dress)
            if (piece.item == info.clothes[i] && piece.link == link) worn &= ~(1u << i);
    burst_links |= u8(1u << link), copy->burst = burst_links;
    if (loud) loud_bursts++, machine->model->bursts_seen++;
    if (burst_links != kAllLinks) return;
    copy->rails = copy->exists = false;
    over = true;
}

void ShownCopy::cut(int link, bool) {
    if (over) return;
    done();
    cut_joints |= u8(1u << link), copy->cut = cut_joints;
}

void ShownCopy::body(Body b, bool loud) {
    if (over) return;
    done();
    CHECK_MSG(state != Body::Dead, "somebody dead has changed (%s)", machine->model->story().c_str());
    dead_loud |= b == Body::Dead && loud;
    told = b;
    if (b == Body::InControl) return;  // he does it by himself, from where he is let go
    copy->falls += copy->body == Body::InControl;
    state = copy->body = b;
    copy->up_at = machine->model->now + 1;
}

void ShownCopy::own_feet() {
    machine->maybe_throw();
    if (over || !copy->rails) return;
    copy->rails = false;
    copy->let_go++;
    for (Machine::OnBody& hand : machine->body)
        if (hand.enemy == id) hand = {};
    if (copy->body == Body::KnockedDown) copy->up_at = machine->model->now;
}

void ShownCopy::stands() {
    if (over || !copy->rails || copy->body != Body::KnockedDown) return;
    CHECK_MSG(told == Body::InControl, "he lies there still (%s)", machine->model->story().c_str());
    state = copy->body = Body::InControl;
}

bool ShownCopy::link(int i, Pose& out) {
    if (over || (copy->burst >> i & 1)) return false;
    out = copy->links[size_t(i)];
    return true;
}

bool ShownCopy::renew() {
    if (!machine->people.hub) return false;
    copy->lent = false;
    machine->people.exchange(*place, std::exchange(copy, nullptr));
    return true;
}

}  // namespace enemies_test
