// Wounds on a body, as the game paints them, kept as a list: what a late joiner has to see, what has to be
// painted when a new one comes, and which of them are there already because the game painted them at the
// moment of the hit. Used for players and for enemies.
#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "base/bytes.hpp"
#include "base/math.hpp"
#include "game/puppet/figure.hpp"

namespace coop::puppet {

/// One wound. Its points are in the space of its link, so it stays where it is on the body in every pose.
struct Mark {
    u8 link = kTorso;
    bool line = false;      // a cut: from `at` to `to`
    Vec3 at, to;
    float radius = 0;       // metres, at `at`
    float to_radius = 0;    // at `to`
    float damage = 0;       // how much skin is gone: a bullet up to 4, a link that exploded 15
    float deform = 0;       // how deep the dent is
    /// Mustard per second that runs from it when it is new. Players only: how an enemy bleeds is a field of his own.
    float bleeding = 0;
};

/// The wound that the game gives its mirror figure when the player loses `amount` health (before difficulty).
Mark wound_of(int link, Vec3 at, float amount);
/// What stays of a link that has burst, on the links beside it (SosigBody.ExplodeLink).
Mark stump_of(int link);
/// How a bullet that costs `amount` health makes an enemy bleed; the game has no such rule for players.
inline float bleeding_of_bullet(float amount) { return 0.1f * std::max(amount, 0.0f); }

/// A round hole with open flesh: a bullet, a blade that has come out, the game's rule for its player. What is blunt leaves none, and a cut is a line.
inline bool is_hole(const Mark& mark) { return mark.damage > 0 && !mark.line; }
/// For the log.
std::string in_words(const Mark&);
/// How much flesh flies at it, 0 to 1 (ProjectileImpactEffectDef.GetPrefabDirect), as on a figure of the game; none at a mere touch.
std::optional<float> flying_from(const Mark&);

/// 7 bytes, 11 for a line. Points within 3 mm; a line is cut off where it is too far away to paint anything.
void write_mark(Writer&, const Mark&);
Mark read_mark(Reader&);

/// Collects what the game paints until it is sent. A blade that is inside a body paints a line in every physics
/// step; lines and balls at the same place become one, but never a dent and a hole: it would be as wide as the dent.
class MarkBatch {
public:
    void add(const Mark&);
    std::span<const Mark> marks() const { return marks_; }
    void clear() { marks_.clear(); }

private:
    std::vector<Mark> marks_;
};

/// The wounds of one body on the machine that decides about them. When the list is full, two old ones that lie
/// close together become one, two dents or two holes; if there are none, the oldest goes.
class MarkList {
public:
    static constexpr int kPlayers = 64, kEnemies = 128;
    explicit MarkList(int most = kPlayers) : most_(most) {}

    /// Who gets to see it.
    enum class For : u8 {
        Everybody,
        Me,  // never told: harm that leaves no wound on a body, and that the game paints on the figures that it draws of its player all the same
    };
    static constexpr int kForMe = 16;  // so many of these at most, beside the others
    void add(const Mark&, For = For::Everybody);
    /// He is healed or has a new body.
    void clear();
    size_t size() const { return entries_.size(); }
    size_t count(For) const;
    const Mark& operator[](size_t i) const { return entries_[i].mark; }  // the oldest first

    /// Something has happened since the last write() that the others have to know.
    bool changed() const { return changed_; }
    /// The state field, for the others.
    void write(Writer&);
    /// The same for a figure on this machine; `mine`: with those that only I see. Look again when edition() is another number.
    void describe(Writer&, bool mine = false) const;
    u32 edition() const { return edition_; }

private:
    friend class MarkView;
    struct Entry {
        u32 number = 0;  // of the newest wound in it; counted through the life of the list
        Mark mark;
        For whom = For::Everybody;
    };
    void make_room(For);

    int most_;
    u32 last_ = 0;     // number of the newest wound
    u32 healed_ = 0;   // all up to here are gone
    u32 written_ = 0;  // the others know all up to here
    bool changed_ = false;
    u32 edition_ = 0;
    std::vector<Entry> entries_;
};

/// The wounds of one body on a machine that shows it: what has to be painted, and what must not be painted again.
class MarkView {
public:
    /// The game has painted this one on the body here, at the moment when my blade or fist hit it, and it was
    /// sent like this to whoever decides. When it comes back in the list it is not painted again; when it does
    /// not come back, it did not count and has to go.
    void painted_here(const Mark&, double now);
    /// The state field, empty when there is none: once when the body is first heard of, what is in it then is
    /// old, and after every change. False: it makes no sense, and nothing has changed.
    bool read(Bytes field);
    /// There is a new body without any paint. Everything is to be painted again, as old wounds.
    void repaint();
    /// The same, but somebody else has painted on this one: all of that goes first.
    void start_over();

    struct Work {
        enum What : u8 {
            Nothing,
            Wipe,   // all paint off
            Paint,
            Bleed,  // it is painted already
        } what = Nothing;
        const Mark* mark = nullptr;  // valid until the next call
        bool fresh = false;          // it has happened just now: it splashes and bleeds
    };
    /// One thing to do. Call it until nothing is left, or some of it in each frame.
    Work next(double now);
    size_t size() const { return entries_.size(); }
    /// The holes among the wounds that the last read() has brought, the oldest first; the first time all that he has.
    template <class F>
    void each_new_hole(F&& f) const {
        for (const Entry& e : entries_)
            if (e.wound.number > before_ && is_hole(e.wound.mark)) f(e.wound.mark);
    }

private:
    struct Entry {
        MarkList::Entry wound;
        Work::What to_do = Work::Nothing;
        bool fresh = false;
    };
    struct Own {
        Mark mark;
        double since = 0;
    };
    static constexpr double kPatience = 3;  // seconds until an own mark that nobody has confirmed goes

    bool take_own(const Mark&);
    void all_again();

    std::vector<Entry> entries_, coming_;
    std::vector<Own> own_;
    u32 last_ = 0, healed_ = 0;  // of the newest field
    u32 before_ = 0;             // the newest wound before that field
    bool known_ = false;         // there was a field
    bool wipe_ = false;
};

}  // namespace coop::puppet
