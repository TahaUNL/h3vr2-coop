// List, Dictionary and HashSet of the C# library. Reading goes straight to memory; everything that
// changes them calls the game's own method. Elements that are references appear as Ref<T>.
//
//     for (Sosig* s : *manager->sosigs()) ...
//     for (auto [key, value] : *dictionary) ...      copies: write with set(key, value)
#pragma once

#include "il2/runtime.hpp"

namespace il2 {

/// Parameter type for a value of type T: managed strings can be given as C++ text.
template <class T>
struct ParamOf {
    using type = T;
};
template <>
struct ParamOf<String*> {
    using type = StringArg;
};
template <class T>
using Param = typename ParamOf<T>::type;

namespace detail {
/// The argument as runtime_invoke wants it: an object pointer itself, a value by address.
inline void* arg(const StringArg& a) { return a.value; }
template <class T>
void* arg(const T& a) {
    if constexpr (std::is_pointer_v<T> && std::is_class_v<std::remove_pointer_t<T>>) return const_cast<void*>(static_cast<const void*>(a));
    else return const_cast<void*>(static_cast<const void*>(&a));
}
struct CollectionDefinition {
    IL2_CLASS list = class_slot("mscorlib.dll", "System.Collections.Generic", "List`1");
    IL2_CLASS dictionary = class_slot("mscorlib.dll", "System.Collections.Generic", "Dictionary`2");
    IL2_CLASS dictionary_entry = class_slot("mscorlib.dll", "System.Collections.Generic", "Dictionary`2/Entry");
    IL2_CLASS hash_set = class_slot("System.Core.dll", "System.Collections.Generic", "HashSet`1");
    IL2_CLASS hash_set_slot = class_slot("System.Core.dll", "System.Collections.Generic", "HashSet`1/Slot");
};
}  // namespace detail

template <class T>
struct List : Object {
    struct F {
        IL2_FIELD items = {slot_of<List>(), "_items", "T[]", 0x10, false};
        IL2_FIELD size = {slot_of<List>(), "_size", "System.Int32", 0x18, false};
    };
    struct M {
        IL2_METHOD ctor = {slot_of<List>(), ".ctor", "", "System.Void", nullptr, 0};
        IL2_METHOD add = {slot_of<List>(), "Add", "T", "System.Void", nullptr, kVirtual};
        IL2_METHOD insert = {slot_of<List>(), "Insert", "System.Int32,T", "System.Void", nullptr, kVirtual};
        IL2_METHOD remove = {slot_of<List>(), "Remove", "T", "System.Boolean", nullptr, kVirtual};
        IL2_METHOD remove_at = {slot_of<List>(), "RemoveAt", "System.Int32", "System.Void", nullptr, kVirtual};
        IL2_METHOD clear = {slot_of<List>(), "Clear", "", "System.Void", nullptr, kVirtual};
        IL2_METHOD index_of = {slot_of<List>(), "IndexOf", "T", "System.Int32", nullptr, kVirtual};
        IL2_METHOD to_array = {slot_of<List>(), "ToArray", "", "T[]", nullptr, 0};
    };

    static List* New() {
        Object* list = allocate(*slot_of<List>());
        invoke(M::ctor, list, nullptr);
        return static_cast<List*>(list);
    }

    int size() const { return *reinterpret_cast<const i32*>(field(F::size, this)); }
    Stored<T>& operator[](int i) const {
        if (unsigned(i) >= unsigned(size())) detail::bad_index(i, size(), "list");
        return (*items())[i];
    }
    void Add(Param<T> item) {
        void* args[] = {detail::arg(item)};
        invoke(M::add, this, args);
    }
    void Insert(i32 index, Param<T> item) {
        void* args[] = {&index, detail::arg(item)};
        invoke(M::insert, this, args);
    }
    bool Remove(Param<T> item) {
        void* args[] = {detail::arg(item)};
        return invoke_as<bool>(M::remove, this, args);
    }
    void RemoveAt(i32 index) {
        void* args[] = {&index};
        invoke(M::remove_at, this, args);
    }
    void Clear() { invoke(M::clear, this, nullptr); }
    i32 IndexOf(Param<T> item) {
        void* args[] = {detail::arg(item)};
        return invoke_as<i32>(M::index_of, this, args);
    }
    bool Contains(Param<T> item) { return IndexOf(item) >= 0; }
    Array<T>* ToArray() { return reinterpret_cast<Array<T>*>(invoke(M::to_array, this, nullptr)); }

    /// Checks the bounds at every step, so the list may change inside the loop (elements can then be
    /// skipped or seen twice, but nothing crashes).
    struct Iterator {
        const List* list;
        int at;
        Stored<T>& operator*() const { return (*list)[at]; }
        Iterator& operator++() {
            at++;
            return *this;
        }
        bool operator!=(std::nullptr_t) const { return at < list->size(); }
    };
    Iterator begin() const { return {this, 0}; }
    std::nullptr_t end() const { return nullptr; }

private:
    Array<T>* items() const { return reinterpret_cast<Ref<Array<T>>*>(field(F::items, this))->get(); }
};

template <class T>
struct ClassOf<List<T>> {
    IL2_CLASS value = closed_slot(&detail::CollectionDefinition::list, slots<T>);
    static constexpr const ClassSlot* slot() { return &value; }
};

namespace detail {

/// Entries of Dictionary and slots of HashSet: free ones have a negative hash code.
template <class K, class V>
struct DictionaryEntry {
    i32 hash;
    i32 next;
    Stored<K> key;
    Stored<V> value;

    struct Layout {
        static constexpr Member members[] = {{"hashCode", 0, "System.Int32", nullptr},
                                             {"next", 4, "System.Int32", nullptr},
                                             {"key", offsetof(DictionaryEntry, key), "TKey", nullptr},
                                             {"value", offsetof(DictionaryEntry, value), "TValue", nullptr},
                                             {}};
        IL2_CLASS slot = value_slot(closed_slot(&CollectionDefinition::dictionary_entry, slots<K, V>), sizeof(DictionaryEntry), members);
    };
};
template <class T>
struct HashSetSlot {
    i32 hash;
    i32 next;
    Stored<T> value;

    struct Layout {
        static constexpr Member members[] = {{"hashCode", 0, "System.Int32", nullptr},
                                             {"next", 4, "System.Int32", nullptr},
                                             {"value", offsetof(HashSetSlot, value), "T", nullptr},
                                             {}};
        IL2_CLASS slot = value_slot(closed_slot(&CollectionDefinition::hash_set_slot, slots<T>), sizeof(HashSetSlot), members);
    };
};

/// Walks an array of entries, skipping free ones; safe when the collection changes meanwhile.
template <class Collection>
struct EntryIterator {
    const Collection* collection;
    int at;
    void settle() {
        while (at < collection->used() && collection->entry(at).hash < 0 && !COOP_MUT("free_entries_shown")) at++;
    }
    decltype(auto) operator*() const { return Collection::expose(collection->entry(at)); }
    EntryIterator& operator++() {
        at++;
        settle();
        return *this;
    }
    bool operator!=(std::nullptr_t) const { return at < collection->used(); }
};

}  // namespace detail

template <class K, class V>
struct Dictionary : Object {
    using Entry = detail::DictionaryEntry<K, V>;
    struct F {
        IL2_FIELD entries = {slot_of<Dictionary>(), "_entries", "System.Collections.Generic.Dictionary.Entry<TKey,TValue>[]", 0x18, false};
        IL2_FIELD count = {slot_of<Dictionary>(), "_count", "System.Int32", 0x20, false};
        IL2_FIELD free_count = {slot_of<Dictionary>(), "_freeCount", "System.Int32", 0x28, false};
    };
    struct M {
        IL2_METHOD ctor = {slot_of<Dictionary>(), ".ctor", "", "System.Void", nullptr, 0};
        IL2_METHOD try_get = {slot_of<Dictionary>(), "TryGetValue", "TKey,TValue&", "System.Boolean", nullptr, kVirtual};
        IL2_METHOD contains = {slot_of<Dictionary>(), "ContainsKey", "TKey", "System.Boolean", nullptr, kVirtual};
        IL2_METHOD set = {slot_of<Dictionary>(), "set_Item", "TKey,TValue", "System.Void", nullptr, kVirtual};
        IL2_METHOD remove = {slot_of<Dictionary>(), "Remove", "TKey", "System.Boolean", nullptr, kVirtual};
        IL2_METHOD clear = {slot_of<Dictionary>(), "Clear", "", "System.Void", nullptr, kVirtual};
    };

    static Dictionary* New() {
        Object* d = allocate(*slot_of<Dictionary>());
        invoke(M::ctor, d, nullptr);
        return static_cast<Dictionary*>(d);
    }

    int size() const { return used() - *reinterpret_cast<const i32*>(field(F::free_count, this)); }
    /// Copies the value of `key` to `value`; false and untouched when there is none.
    bool TryGetValue(Param<K> key, V& value) {
        V found{};
        void* args[] = {detail::arg(key), &found};
        if (!invoke_as<bool>(M::try_get, this, args)) return false;
        value = found;
        return true;
    }
    /// The value of `key`, or `other` when there is none.
    V find(Param<K> key, V other = V{}) {
        TryGetValue(key, other);
        return other;
    }
    bool ContainsKey(Param<K> key) {
        void* args[] = {detail::arg(key)};
        return invoke_as<bool>(M::contains, this, args);
    }
    void set(Param<K> key, Param<V> value) {
        void* args[] = {detail::arg(key), detail::arg(value)};
        invoke(M::set, this, args);
    }
    bool Remove(Param<K> key) {
        void* args[] = {detail::arg(key)};
        return invoke_as<bool>(M::remove, this, args);
    }
    void Clear() { invoke(M::clear, this, nullptr); }

    /// One entry, copied: a reference would be to something else as soon as the loop removes or adds entries.
    struct Item {
        const K key;
        const V value;
    };
    detail::EntryIterator<Dictionary> begin() const {
        detail::EntryIterator<Dictionary> it{this, 0};
        it.settle();
        return it;
    }
    std::nullptr_t end() const { return nullptr; }

    int used() const { return *reinterpret_cast<const i32*>(field(F::count, this)); }
    Entry& entry(int i) const { return (*entries())[i]; }
    static Item expose(const Entry& e) { return {e.key, e.value}; }

private:
    Array<Entry>* entries() const { return reinterpret_cast<Ref<Array<Entry>>*>(field(F::entries, this))->get(); }
};

template <class K, class V>
struct ClassOf<Dictionary<K, V>> {
    IL2_CLASS value = closed_slot(&detail::CollectionDefinition::dictionary, slots<K, V>);
    static constexpr const ClassSlot* slot() { return &value; }
};

template <class T>
struct HashSet : Object {
    using Slot = detail::HashSetSlot<T>;
    struct F {
        IL2_FIELD slots_ = {slot_of<HashSet>(), "_slots", "System.Collections.Generic.HashSet.Slot<T>[]", 0x18, false};
        IL2_FIELD count = {slot_of<HashSet>(), "_count", "System.Int32", 0x20, false};
        IL2_FIELD last_index = {slot_of<HashSet>(), "_lastIndex", "System.Int32", 0x24, false};
    };
    struct M {
        IL2_METHOD ctor = {slot_of<HashSet>(), ".ctor", "", "System.Void", nullptr, 0};
        IL2_METHOD add = {slot_of<HashSet>(), "Add", "T", "System.Boolean", nullptr, kVirtual};
        IL2_METHOD contains = {slot_of<HashSet>(), "Contains", "T", "System.Boolean", nullptr, kVirtual};
        IL2_METHOD remove = {slot_of<HashSet>(), "Remove", "T", "System.Boolean", nullptr, kVirtual};
        IL2_METHOD clear = {slot_of<HashSet>(), "Clear", "", "System.Void", nullptr, kVirtual};
    };

    static HashSet* New() {
        Object* s = allocate(*slot_of<HashSet>());
        invoke(M::ctor, s, nullptr);
        return static_cast<HashSet*>(s);
    }

    int size() const { return *reinterpret_cast<const i32*>(field(F::count, this)); }
    bool Add(Param<T> item) {
        void* args[] = {detail::arg(item)};
        return invoke_as<bool>(M::add, this, args);
    }
    bool Contains(Param<T> item) {
        void* args[] = {detail::arg(item)};
        return invoke_as<bool>(M::contains, this, args);
    }
    bool Remove(Param<T> item) {
        void* args[] = {detail::arg(item)};
        return invoke_as<bool>(M::remove, this, args);
    }
    void Clear() { invoke(M::clear, this, nullptr); }

    detail::EntryIterator<HashSet> begin() const {
        detail::EntryIterator<HashSet> it{this, 0};
        it.settle();
        return it;
    }
    std::nullptr_t end() const { return nullptr; }

    int used() const { return *reinterpret_cast<const i32*>(field(F::last_index, this)); }
    Slot& entry(int i) const { return (*all())[i]; }
    static T expose(const Slot& s) { return s.value; }

private:
    Array<Slot>* all() const { return reinterpret_cast<Ref<Array<Slot>>*>(field(F::slots_, this))->get(); }
};
template <class T>
struct ClassOf<HashSet<T>> {
    IL2_CLASS value = closed_slot(&detail::CollectionDefinition::hash_set, slots<T>);
    static constexpr const ClassSlot* slot() { return &value; }
};

}  // namespace il2
