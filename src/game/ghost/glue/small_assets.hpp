// Pictures that are put into a material of our own: reticles, flags, what is printed on a box. Loaded in the background,
// shared by all ghosts that show them, and kept for a while, because they are small.
#pragma once

#include <memory>
#include <string>
#include <unordered_map>

#include "game/content/loading.hpp"

namespace game {
struct InternalReference;
struct Texture;
}  // namespace game

namespace coop::ghost::glue {

class SmallAssets {
    struct Entry {
        content::Loading asset;
        int users = 0;
        double unused_since = -1;
    };

public:
    /// One user of a picture.
    class Ref {
    public:
        Ref() = default;
        ~Ref() { reset(); }
        Ref(Ref&& other) noexcept : entry_(std::move(other.entry_)) {}
        Ref& operator=(Ref&& other) noexcept {
            if (this != &other) reset(), entry_ = std::move(other.entry_);
            return *this;
        }
        void reset() {
            if (entry_) entry_->users--;
            entry_.reset();
        }
        explicit operator bool() const { return entry_ != nullptr; }
        /// Still on its way.
        bool busy() const { return entry_ && entry_->asset.busy(); }
        /// Null while it is on its way, and when there is none.
        ::game::Texture* texture() const;

    private:
        friend class SmallAssets;
        explicit Ref(std::shared_ptr<Entry> entry) : entry_(std::move(entry)) { entry_->users++; }
        std::shared_ptr<Entry> entry_;
    };

    /// Nothing for a null or empty reference.
    Ref get(::game::InternalReference* what);
    void update(double now);
    /// Those that nobody uses go without waiting for their time. False: one is still on its way.
    bool let_go();
    size_t size() const { return entries_.size(); }

private:
    std::unordered_map<std::string, std::shared_ptr<Entry>> entries_;
};

SmallAssets& small_assets();

}  // namespace coop::ghost::glue
