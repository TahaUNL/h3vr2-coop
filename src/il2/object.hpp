// Managed objects as C++ sees them. A pointer to one of these types is what C# calls a reference;
// none of them owns anything. Pointers in local variables and arguments keep an object alive (the
// collector scans our stack); everything that outlives the function needs a Handle (runtime.hpp).
#pragma once

#include <concepts>
#include <string>
#include <string_view>
#include <type_traits>

#include "base/math.hpp"
#include "base/mutation.hpp"
#include "base/types.hpp"
#include "il2/api.hpp"
#include "il2/error.hpp"

namespace il2 {

/// System.Object, the base of every reference type. Never created or copied in C++.
struct Object {
    Class* klass;
    void* monitor;

    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;

    String* ToString();
    bool Equals(Object* other);
    i32 GetHashCode();
};
static_assert(sizeof(Object) == 16);

namespace detail {
/// Stores a reference in managed memory and tells the garbage collector.
void store_reference(void* field, const void* value);
/// `this == nullptr` in a member function. The mod is compiled with -fno-delete-null-pointer-checks,
/// so that a call on null ends in an Error and not in a crash.
inline bool is_null(const void* self) { return self == nullptr; }
}  // namespace detail

/// A reference that lives in managed memory: a field, an array element, a member of a managed
/// struct. Reads like a plain pointer; an assignment goes through the write barrier.
template <class T>
class Ref {
public:
    Ref() = default;
    Ref(T* value) : value_(value) {}
    Ref(std::nullptr_t) {}
    Ref(const Ref&) = default;
    Ref& operator=(const Ref& other) { return *this = other.value_; }
    Ref& operator=(T* value) {
        detail::store_reference(&value_, value);
        return *this;
    }

    operator T*() const { return value_; }
    T* operator->() const { return value_; }
    T* get() const { return value_; }

private:
    T* value_ = nullptr;
};
static_assert(std::is_trivially_copy_constructible_v<Ref<Object>> && std::is_trivially_destructible_v<Ref<Object>>,
              "structs with references are passed by value to and from the game");

/// A reference inside a union, where Ref cannot be. Only for reading.
template <class T>
struct RawRef {
    operator T*() const { return value; }
    T* operator->() const { return value; }
    T* value;
};

/// How a value of C++ type T is stored in managed memory: pointers to managed types become Ref.
template <class T>
struct StoredAs {
    using type = T;
};
template <class T>
    requires std::is_class_v<T>
struct StoredAs<T*> {
    using type = Ref<T>;
};
template <class T>
using Stored = typename StoredAs<T>::type;

// ---- strings

struct String : Object {
    int size() const;               // UTF-16 units
    const char16_t* data() const;
    std::u16string_view view() const { return {data(), size_t(size())}; }
};

/// UTF-8 text of a managed string; empty for null.
std::string to_utf8(const String* s);
String* new_string(std::string_view utf8);
String* new_string(std::u16string_view utf16);

/// Parameter type of generated methods that take a C# string: accepts a managed string or C++ text.
struct StringArg {
    StringArg(String* s) : value(s) {}
    StringArg(const Ref<String>& s) : value(s) {}
    StringArg(std::nullptr_t) : value(nullptr) {}
    StringArg(const char* utf8) : value(utf8 ? new_string(std::string_view(utf8)) : nullptr) {}
    StringArg(std::string_view utf8) : value(new_string(utf8)) {}
    StringArg(const std::string& utf8) : value(new_string(std::string_view(utf8))) {}
    String* value;
};
/// Everything that can be given for a C# string.
template <class T>
concept Text = std::is_convertible_v<const T&, StringArg>;

// ---- arrays

template <class T>
Class* class_of();

namespace detail {
[[noreturn]] void bad_index(long long index, long long size, const char* what);
[[noreturn]] void null_access(const char* what);
/// Before memory of the game is read as an array of T: throws when structs or enums of that name look different there.
template <class T>
void check_elements() {
    if constexpr (std::is_class_v<T> || std::is_enum_v<T>)
        if (!COOP_MUT("elements_not_compared")) class_of<T>();
}
}  // namespace detail

/// T[] : `for (Sosig* s : *array)`, `(*array)[i] = s`.
template <class T>
struct Array : Object {
    void* bounds;
    uintptr_t length;

    int size() const {
        if (detail::is_null(this)) detail::null_access("array");
        return int(length);
    }
    Stored<T>* data() const {
        detail::check_elements<T>();
        return const_cast<Stored<T>*>(reinterpret_cast<const Stored<T>*>(this + 1));
    }
    Stored<T>& operator[](int i) const {
        if (unsigned(i) >= unsigned(size()) && !COOP_MUT("index_unchecked")) detail::bad_index(i, size(), "array");
        return data()[i];
    }
    Stored<T>* begin() const { return data(); }
    Stored<T>* end() const { return data() + size(); }
};
static_assert(sizeof(Array<i32>) == 32);

/// T[,] and T[,,]: `grid->at(x, y)`.
template <class T, int Rank>
struct MdArray : Object {
    struct Bound {
        uintptr_t length;
        i32 lower;
    };
    Bound* bounds;
    uintptr_t length;

    int size(int dimension) const {
        if (detail::is_null(this)) detail::null_access("array");
        if (unsigned(dimension) >= unsigned(Rank)) detail::bad_index(dimension, Rank, "array dimension");
        return int(bounds[dimension].length);
    }
    template <class... I>
        requires(sizeof...(I) == Rank)
    Stored<T>& at(I... index) const {
        const int wanted[] = {int(index)...};
        size_t flat = 0;
        for (int d = 0; d < Rank; d++) {
            const int n = size(d), i = wanted[d] - bounds[d].lower;
            if (unsigned(i) >= unsigned(n)) detail::bad_index(wanted[d], n, "array");
            flat = flat * size_t(n) + size_t(i);
        }
        detail::check_elements<T>();
        return const_cast<Stored<T>*>(reinterpret_cast<const Stored<T>*>(this + 1))[flat];
    }
};

// ---- small value types of the C# library

/// T? for value types. Empty by default; `if (n) use(*n);`
template <class T>
struct Nullable {
    bool has = false;
    T value{};

    Nullable() = default;
    Nullable(const T& v) : has(true), value(v) {}
    explicit operator bool() const { return has; }
    const T& operator*() const {
        if (!has) fail("empty Nullable read");
        return value;
    }
    const T* operator->() const { return &**this; }
    T value_or(const T& other) const { return has ? value : other; }
};

template <class K, class V>
struct KeyValuePair {
    Stored<K> key;
    Stored<V> value;
};

template <class... T>
struct ValueTuple;
template <class A>
struct ValueTuple<A> {
    Stored<A> Item1;
};
template <class A, class B>
struct ValueTuple<A, B> {
    Stored<A> Item1;
    Stored<B> Item2;
};
template <class A, class B, class C>
struct ValueTuple<A, B, C> {
    Stored<A> Item1;
    Stored<B> Item2;
    Stored<C> Item3;
};
template <class A, class B, class C, class D>
struct ValueTuple<A, B, C, D> {
    Stored<A> Item1;
    Stored<B> Item2;
    Stored<C> Item3;
    Stored<D> Item4;
};
template <class A, class B, class C, class D, class E>
struct ValueTuple<A, B, C, D, E> {
    Stored<A> Item1;
    Stored<B> Item2;
    Stored<C> Item3;
    Stored<D> Item4;
    Stored<E> Item5;
};
template <class A, class B, class C, class D, class E, class F>
struct ValueTuple<A, B, C, D, E, F> {
    Stored<A> Item1;
    Stored<B> Item2;
    Stored<C> Item3;
    Stored<D> Item4;
    Stored<E> Item5;
    Stored<F> Item6;
};
template <class A, class B, class C, class D, class E, class F, class G>
struct ValueTuple<A, B, C, D, E, F, G> {
    Stored<A> Item1;
    Stored<B> Item2;
    Stored<C> Item3;
    Stored<D> Item4;
    Stored<E> Item5;
    Stored<F> Item6;
    Stored<G> Item7;
};

}  // namespace il2
