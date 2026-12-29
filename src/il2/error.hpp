// The one exception type of the mod. It is thrown where something goes wrong and caught by
// coop::guard at the edge of a feature, nowhere in between.
#pragma once

#include <exception>
#include <string>

namespace il2 {

class Error : public std::exception {
public:
    enum class Kind {
        Managed,        // the game threw an exception; its type and message are in the first line, its stack behind that
        MissingSymbol,  // this game does not have the class, method or field (or in another shape)
        NullObject,     // a call or an access on null
        DeadObject,     // a method call on a Unity object that has been destroyed
        BadCast,        // an object is not of the type it was asked to be
        Other,
    };

    Error(Kind error_kind, std::string message) : kind(error_kind), text(std::move(message)) {}
    const char* what() const noexcept override { return text.c_str(); }

    Kind kind;
    std::string text;
};

const char* to_string(Error::Kind kind);

/// Throws an Error of kind Other with a printf-style text.
[[noreturn]] void fail(const char* format, ...);

}  // namespace il2
