// Runs this test program once more, for one thing that does not end well.
#pragma once

#include <functional>
#include <string>

namespace coop::mod {

struct Ended {
    bool started = false;
    bool badly = false;  // by a signal, an exception or by force
    int code = 0;        // exit code; else the signal or the exception
};
/// `mode` and `folder` arrive in the child as --child and --folder. `meanwhile` is called again and again
/// while it runs; when it returns true the child is ended by force, as Android does it.
Ended run_child(const std::string& mode, const std::string& folder, const std::function<bool()>& meanwhile = {});

}  // namespace coop::mod
