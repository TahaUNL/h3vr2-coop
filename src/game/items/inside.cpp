#include "game/items/inside.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

#include "base/mutation.hpp"

namespace coop::items {

namespace {

constexpr size_t kMost = 256;  // more than any bag has cells
constexpr float kSamePlace = 0.002f, kSameWay = 0.5f * kDegToRad;  // of one joined thing beside another one: what has gone through a few matrices

/// Where the words end that begin here, behind their first mark. npos: nowhere.
size_t end_of_words(std::string_view text, size_t at) {
    for (;;) {
        const size_t end = text.find('"', at);
        if (end == text.npos) return end;
        // The game writes no such sign, but for a name with a mark in it.
        size_t before = end;
        while (before > at && text[before - 1] == '\\') before--;
        if ((end - before) % 2 == 0) return end;
        at = end + 1;
    }
}

/// Walks over the save text of the game, which is JSON, and keeps nothing. What is not asked for is passed over.
class Walk {
public:
    explicit Walk(std::string_view text) : text_(text) {}
    bool fine() const { return fine_; }

    /// f(name) for each member of an object, in front of its value; the same for the elements of a list, f(number). It says whether it
    /// has gone over the value.
    template <class F>
    void object(F&& f) {
        each('{', '}', [&](int) {
            const std::string_view name = words();
            take(':');
            return f(name);
        });
    }
    template <class F>
    void list(F&& f) {
        each('[', ']', f);
    }
    std::string_view words() {
        if (!take('"')) return {};
        const size_t from = at_, end = end_of_words(text_, at_);
        if (end == text_.npos) return fail(), std::string_view{};
        at_ = end + 1;
        return text_.substr(from, end - from);
    }
    /// Any number.
    float number() {
        const size_t from = at_;
        while (std::string_view("+-.eE0123456789").find(peek()) != std::string_view::npos && peek() != '\0') at_++;
        const std::string digits(text_.substr(from, std::min<size_t>(at_ - from, 40)));
        char* end = nullptr;
        const float v = std::strtof(digits.c_str(), &end);
        if (digits.empty() || end != digits.c_str() + digits.size() || !std::isfinite(v)) return fail(), 0.0f;
        return v;
    }
    /// The next value as it stands there.
    std::string_view value() {
        const size_t from = at_;
        pass();
        return fine_ ? text_.substr(from, at_ - from) : std::string_view{};
    }
    size_t at() const { return at_; }
    int whole() {
        int v = 0;
        const bool negative = peek() == '-';
        at_ += negative;
        if (peek() < '0' || peek() > '9') fail();
        for (; peek() >= '0' && peek() <= '9'; at_++) v = std::min(v * 10 + (peek() - '0'), 1 << 20);
        return negative ? -v : v;
    }

private:
    char peek() const { return at_ < text_.size() ? text_[at_] : '\0'; }
    void fail() { fine_ = false, at_ = text_.size(); }
    bool take(char c) {
        if (peek() != c) return fail(), false;
        return at_++, true;
    }
    template <class F>
    void each(char open, char close, F&& f) {
        if (!take(open)) return;
        if (peek() == close) return void(at_++);
        for (int i = 0; fine_; i++) {
            if (!f(i)) pass();
            if (peek() == close) return void(at_++);
            take(',');
        }
    }
    /// Over a value, however deep. Most of a text is passed over, by whoever has a bag open each time that something goes in or out.
    void pass() {
        const char* const text = text_.data();
        const size_t size = text_.size();
        size_t at = at_;
        for (int depth = 0;;) {
            if (at >= size || text[at] == '\0') return fail();
            switch (text[at]) {
                case '"': {
                    const size_t end = end_of_words(text_, at + 1);
                    if (end == text_.npos) return fail();
                    at = end;
                    break;
                }
                case '{':
                case '[': depth++; break;
                case '}':
                case ']':
                    if (depth == 0) return void(at_ = at);
                    depth--;
                    break;
                case ',':
                    if (depth == 0) return void(at_ = at);
                    break;
                default: break;
            }
            at++;
            if (depth == 0 && at < size && (text[at] == ',' || text[at] == '}' || text[at] == ']')) return void(at_ = at);
        }
    }

    std::string_view text_;
    size_t at_ = 0;
    bool fine_ = true;
};

}  // namespace

std::vector<ghost::Lies> what_lies_in(const Payload& p) {
    std::vector<ghost::Lies> all;
    if (p.text.empty()) return all;
    Walk w(p.text);
    const auto two = [&](int& x, int& y) {
        w.list([&](int i) { return i < 2 ? ((i ? y : x) = w.whole(), true) : false; });
        return true;
    };
    w.object([&](std::string_view name) {
        if (name != "Objects") return false;
        w.list([&](int number) {
            if (number > 0) return false;
            w.object([&](std::string_view of_thing) {
                if (of_thing != "Components") return false;
                w.list([&](int) {
                    std::string_view pocket;
                    w.object([&](std::string_view of_part) {
                        if (of_part == "Id") return pocket = w.words(), true;
                        if (of_part != "State") return false;
                        w.object([&](std::string_view of_state) {
                            if (of_state != "items") return false;
                            w.list([&](int) {
                                if (all.size() == kMost) return false;
                                ghost::Lies one{std::string(pocket)};
                                w.object([&](std::string_view what) {
                                    if (what == "rectMin") return two(one.x, one.y);
                                    return what == "rectSize" && two(one.across, one.up);
                                });
                                all.push_back(std::move(one));
                                return true;
                            });
                            return true;
                        });
                        return true;
                    });
                    return true;
                });
                return true;
            });
            return true;
        });
        return true;
    });
    if (!w.fine() || COOP_MUT("open_bags_look_empty")) all.clear();
    return all;
}

int objects_in(std::string_view text) {
    // Each of them says where it is, and nothing else in there has such a member. A name that a player could choose is not in it.
    constexpr std::string_view kEach = "\"Transform\":{\"Position\":";
    int n = 0;
    for (size_t at = 0; (at = text.find(kEach, at)) != text.npos; at += kEach.size()) n++;
    return n;
}

bool same_object(std::string_view stack, int number, std::string_view other, int which) {
    // Its definition, its number and its parts.
    const auto parts = [](std::string_view text, int which) {
        std::vector<std::string_view> all;
        Walk w(text);
        w.object([&](std::string_view name) {
            if (name != "Objects") return false;
            w.list([&](int i) {
                if (i != which) return false;
                w.object([&](std::string_view of_thing) {
                    if (of_thing == "Transform") return false;
                    all.push_back(of_thing);
                    all.push_back(w.value());
                    return true;
                });
                return true;
            });
            return true;
        });
        if (!w.fine()) all.clear();
        return all;
    };
    const std::vector<std::string_view> a = parts(stack, number), b = parts(other, which);
    return !a.empty() && std::equal(a.begin(), a.end(), b.begin(), b.end(), [](std::string_view x, std::string_view y) { return same_text(x, y); });
}

namespace {
/// A text of the game taken apart: every object with its own parts and with where it is, and what else is said about all of them.
struct Group {
    struct One {
        std::vector<std::string_view> parts;
        Pose at;
    };
    std::vector<One> objects;
    std::vector<std::string_view> rest;

    explicit Group(std::string_view text) {
        Walk w(text);
        const auto numbers = [&](auto&& f) {
            w.list([&](int i) { return f(i, w.number()), true; });
            return true;
        };
        w.object([&](std::string_view name) {
            if (name == "GridSize") return false;
            if (name != "Objects") return rest.push_back(name), rest.push_back(w.value()), true;
            w.list([&](int) {
                One& one = objects.emplace_back();
                w.object([&](std::string_view of_thing) {
                    if (of_thing != "Transform") return one.parts.push_back(of_thing), one.parts.push_back(w.value()), true;
                    w.object([&](std::string_view what) {
                        if (what == "Position") return numbers([&](int i, float v) { (i == 0 ? one.at.p.x : i == 1 ? one.at.p.y : one.at.p.z) = v; });
                        if (what == "Rotation") return numbers([&](int i, float v) { (i == 0 ? one.at.q.x : i == 1 ? one.at.q.y : i == 2 ? one.at.q.z : one.at.q.w) = v; });
                        return false;
                    });
                    return true;
                });
                return true;
            });
            return true;
        });
        if (!w.fine()) objects.clear();
    }
};
}  // namespace

bool same_group(std::string_view a, std::string_view b) {
    const Group x(a), y(b);
    const auto same = [](std::string_view one, std::string_view other) { return same_text(one, other); };
    if (x.objects.empty() || x.objects.size() != y.objects.size() || !std::equal(x.rest.begin(), x.rest.end(), y.rest.begin(), y.rest.end(), same)) return false;
    for (size_t i = 0; i < x.objects.size(); i++) {
        const Group::One &one = x.objects[i], &other = y.objects[i];
        if (!std::equal(one.parts.begin(), one.parts.end(), other.parts.begin(), other.parts.end(), same)) return false;
        const auto beside = [i](const Group& g) { return relative({g.objects[0].at.p, normalized(g.objects[0].at.q)}, {g.objects[i].at.p, normalized(g.objects[i].at.q)}); };
        const Pose p = beside(x), q = beside(y);
        if (distance(p.p, q.p) > kSamePlace || angle_between(p.q, q.q) > kSameWay) return false;
    }
    return true;
}

bool take_to_pieces(std::string_view text, BagText& out) {
    out.rest.clear();
    out.things.clear();
    Walk w(text);
    size_t kept = 0;     // up to here the text is in `rest`
    int pockets = 0, objects = 0;
    bool too_many = false;
    const auto numbers = [&](auto&& f) {
        w.list([&](int i) { return f(i, w.number()), true; });
        return true;
    };
    const auto item = [&](std::string_view pocket) {
        Lying one;
        one.pocket = pocket;
        one.number = pockets - 1;
        w.object([&](std::string_view what) {
            if (what == "contents") return one.text = w.value(), true;
            if (what == "rectMin") return numbers([&](int i, float v) { (i ? one.at.y : one.at.x) = int(v); });
            if (what == "rectSize") return numbers([&](int i, float v) { (i ? one.at.up : one.at.across) = int(v); });
            if (what == "position") return numbers([&](int i, float v) { (i == 0 ? one.pose.p.x : i == 1 ? one.pose.p.y : one.pose.p.z) = v; });
            if (what == "rotation") return numbers([&](int i, float v) { (i == 0 ? one.pose.q.x : i == 1 ? one.pose.q.y : i == 2 ? one.pose.q.z : one.pose.q.w) = v; });
            return false;
        });
        one.count = objects_in(one.text);
        one.first = 1 + objects;
        objects += one.count;
        too_many |= out.things.size() == kMost;
        if (!too_many) out.things.push_back(one);
        return true;
    };
    w.object([&](std::string_view name) {
        if (name != "Objects") return false;
        w.list([&](int number) {
            if (number > 0) return false;
            w.object([&](std::string_view of_thing) {
                if (of_thing != "Components") return false;
                w.list([&](int) {
                    std::string_view pocket;
                    w.object([&](std::string_view of_part) {
                        if (of_part == "Id") return pocket = w.words(), true;
                        if (of_part != "State") return false;
                        w.object([&](std::string_view of_state) {
                            if (of_state != "items") return false;
                            pockets++;
                            const size_t from = w.at();
                            w.list([&](int) { return item(pocket); });
                            out.rest.append(text, kept, from - kept);
                            out.rest += "[]";
                            kept = w.at();
                            return true;
                        });
                        return true;
                    });
                    return true;
                });
                return true;
            });
            return true;
        });
        return true;
    });
    out.rest.append(text, kept);
    const bool sane = std::all_of(out.things.begin(), out.things.end(), [](const Lying& one) {
        return one.count > 0 && one.at.across > 0 && one.at.up > 0 && one.at.x >= 0 && one.at.y >= 0 && one.at.x + one.at.across <= 64 && one.at.y + one.at.up <= 64 && finite(one.pose) &&
               length_sq(one.pose.p) < 100 && std::fabs(one.pose.q.x) + std::fabs(one.pose.q.y) + std::fabs(one.pose.q.z) + std::fabs(one.pose.q.w) > 0.5f;
    });
    if (w.fine() && pockets > 0 && !too_many && sane) return true;
    out.rest.clear();
    out.things.clear();
    return false;
}

bool same_place(const Lying& a, const Lying& b) {
    return a.number == b.number && a.at.x == b.at.x && a.at.y == b.at.y && a.at.across == b.at.across && a.at.up == b.at.up &&
           (angle_between(normalized(a.pose.q), normalized(b.pose.q)) < 45 * kDegToRad || COOP_MUT("it_lies_the_wrong_way_round"));
}

std::vector<Extra> extras_of(const Lying& one, std::span<const Extra> all) {
    std::vector<Extra> own;
    for (Extra e : all)
        if (e.part >= one.first && e.part < one.first + one.count) e.part = u8(e.part - one.first), own.push_back(e);
    return own;
}

bool same_thing(const Lying& a, std::span<const Extra> a_extras, const Lying& b, std::span<const Extra> b_extras) {
    return same_place(a, b) && same_text(a.text, b.text) && same_extras(extras_of(a, a_extras), extras_of(b, b_extras));
}

bool hangs(const Payload& p) {
    return std::any_of(p.extras.begin(), p.extras.end(), [](const Extra& e) { return e.what == What::BagHangs && e.part == 0 && e.value != 0; });
}

}  // namespace coop::items
