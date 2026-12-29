#include "fakes.hpp"

#include "helpers.hpp"
#include "il2/error.hpp"

namespace coop::mod {

void Recorder::tell(const char* what, int number) {
    if (*what) told.push_back(std::string(feature.name) + "." + what + (number < 0 ? "" : std::to_string(number)));
    TestClock::now += takes;
    if (!bad.empty() && (bad == "*" || bad == what)) throw il2::Error(il2::Error::Kind::Other, "asked to fail");
}

}  // namespace coop::mod
