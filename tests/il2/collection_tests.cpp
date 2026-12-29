// List, Dictionary and HashSet on hand-made memory, with the layouts of the C# library.
#include "fake_game.hpp"
#include "testing.hpp"

using namespace fake;
using game::Sosig;

namespace {

/// Classes of List<Sosig>, Dictionary<int, Sosig> and HashSet<int>.
void add_collections() {
    const char *core = "mscorlib.dll", *space = "System.Collections.Generic";
    FakeClass *i32 = find("System.Int32"), *sosig_class = find("Game.Sosig");
    FakeClass* t = find("T");
    add_class(core, "", "TKey");
    add_class(core, "", "TValue");

    auto list_members = [&](FakeClass* k, FakeClass* item) {
        add_field(k, "_items", array_of(item), 16);
        add_field(k, "_size", i32, 24);
        add_method_raw(k, "RemoveAt", type_of(find("System.Void")), {type_of(i32)}, reinterpret_cast<void*>(+[](il2::List<Sosig*>* self, int at, const il2::MethodInfo*) {
                           int& size = *reinterpret_cast<int*>(reinterpret_cast<char*>(self) + 24);
                           for (int i = at; i + 1 < size; i++) (*self)[i] = (*self)[i + 1].get();
                           size--;
                       }),
                       &InvokerOf<void(il2::List<Sosig*>*, int), false>::run, 0x40);
    };
    FakeClass* list = add_class(core, space, "List`1");
    list_members(list, t);
    list_members(add_closed(list, {sosig_class}), sosig_class);

    auto entry_fields = [&](FakeClass* k, FakeClass* key, FakeClass* value, int value_at, int size) {
        add_field(k, "hashCode", i32, 16);
        add_field(k, "next", i32, 20);
        add_field(k, "key", key, 24);
        add_field(k, "value", value, 16 + value_at);
        k->size = 16 + size;
    };
    FakeClass* dictionary = add_class(core, space, "Dictionary`2");
    FakeClass* entry = add_nested(dictionary, "Entry");
    entry->is_value = true;
    entry->shown = "System.Collections.Generic.Dictionary.Entry<TKey,TValue>";
    entry_fields(entry, find("TKey"), find("TValue"), 16, 24);
    FakeClass* closed_entry = add_closed(entry, {i32, sosig_class});
    closed_entry->shown = "System.Collections.Generic.Dictionary.Entry<TKey,TValue><System.Int32,Game.Sosig>";
    entry_fields(closed_entry, i32, sosig_class, 16, 24);
    auto dictionary_fields = [&](FakeClass* k, FakeClass* e) {
        add_field(k, "_entries", array_of(e), 24);
        add_field(k, "_count", i32, 32);
        add_field(k, "_freeCount", i32, 40);
    };
    dictionary_fields(dictionary, entry);
    FakeClass* closed_dictionary = add_closed(dictionary, {i32, sosig_class});
    dictionary_fields(closed_dictionary, closed_entry);
    using Map = il2::Dictionary<int, Sosig*>;
    for (auto [k, key] : {std::pair{dictionary, "TKey"}, {closed_dictionary, "System.Int32"}})
        add_method<bool(Map*, int)>(k, "Remove", +[](Map* self, int wanted, const il2::MethodInfo*) {
            for (int i = 0; i < self->used(); i++) {
                Map::Entry& e = self->entry(i);
                if (e.hash < 0 || e.key != wanted) continue;
                e.hash = -1;
                e.key = 0;
                e.value = nullptr;
                ++*reinterpret_cast<int*>(reinterpret_cast<char*>(self) + 40);
                return true;
            }
            return false;
        }, "System.Boolean", {key}, 0x40);

    FakeClass* set = add_class("System.Core.dll", space, "HashSet`1");
    FakeClass* slot = add_nested(set, "Slot");
    slot->is_value = true;
    slot->shown = "System.Collections.Generic.HashSet.Slot<T>";
    FakeClass* closed_slot = add_closed(slot, {i32});
    closed_slot->shown = "System.Collections.Generic.HashSet.Slot<T><System.Int32>";
    for (auto [k, value] : {std::pair{slot, t}, {closed_slot, i32}}) {
        add_field(k, "hashCode", i32, 16);
        add_field(k, "next", i32, 20);
        add_field(k, "value", value, 24);
        k->size = 28;
    }
    auto set_fields = [&](FakeClass* k, FakeClass* s) {
        add_field(k, "_slots", array_of(s), 24);
        add_field(k, "_count", i32, 32);
        add_field(k, "_lastIndex", i32, 36);
    };
    set_fields(set, slot);
    set_fields(add_closed(set, {i32}), closed_slot);
}

template <class T>
T& at(il2::Object* o, int offset) {
    return *reinterpret_cast<T*>(reinterpret_cast<char*>(o) + offset);
}

il2::List<Sosig*>* list_of(std::initializer_list<Sosig*> items) {
    il2::Object* list = new_object(find("System.Collections.Generic.List<Game.Sosig>"));
    il2::Array<Sosig*>* array = il2::new_array<Sosig*>(int(items.size()) + 2);  // spare room, as after growing
    int n = 0;
    for (Sosig* s : items) (*array)[n++] = s;
    at<il2::Object*>(list, 16) = array;
    at<int>(list, 24) = n;
    return static_cast<il2::List<Sosig*>*>(list);
}

}  // namespace

TEST(ListShowsItsElementsOnly) {
    start_game();
    add_collections();
    Sosig *a = sosig(), *b = sosig();
    auto* list = list_of({a, b});
    CHECK_EQ(list->size(), 2);
    int n = 0;
    for (Sosig* s : *list) CHECK(s == (n++ == 0 ? a : b));
    CHECK_EQ(n, 2);
    (*list)[1] = a;
    CHECK((*list)[1] == a);
    try {
        (void)(*list)[2];
        CHECK(false);
    } catch (const il2::Error& e) {
        CHECK_EQ(e.text, std::string("index 2 is outside the list of 2"));
    }
}

TEST(ListMayShrinkInsideTheLoop) {
    start_game();
    add_collections();
    auto* list = list_of({sosig(), sosig(), sosig(), sosig()});
    int seen_count = 0;
    for (Sosig* s : *list) {
        CHECK(s != nullptr);
        seen_count++;
        list->RemoveAt(0);
    }
    CHECK_EQ(seen_count, 2);
    CHECK_EQ(list->size(), 2);
}

using Map = il2::Dictionary<int, Sosig*>;
static_assert(sizeof(Map::Entry) == 24);

/// Keys 0, 2 and 3 with these values; two more were removed again.
Map* map_of(Sosig* (&s)[3]) {
    il2::Object* map = new_object(find("System.Collections.Generic.Dictionary<System.Int32,Game.Sosig>"));
    il2::Array<Map::Entry>* entries = il2::new_array<Map::Entry>(8);
    const int hashes[] = {5, -1, 7, 9, -1};
    int next = 0;
    for (int i = 0; i < 5; i++) {
        Map::Entry& e = entries->data()[i];
        e.hash = hashes[i];
        e.key = i;
        if (hashes[i] >= 0) e.value = s[next++];
    }
    at<il2::Object*>(map, 24) = entries;
    at<int>(map, 32) = 5;
    at<int>(map, 40) = 2;
    return static_cast<Map*>(map);
}

TEST(DictionarySkipsFreeEntries) {
    start_game();
    add_collections();
    Sosig* s[3] = {sosig(), sosig(), sosig()};
    Map* d = map_of(s);
    CHECK_EQ(d->size(), 3);
    std::string keys;
    int n = 0;
    for (auto [key, value] : *d) {
        keys += std::to_string(key) + " ";
        CHECK(value == s[n++]);
    }
    CHECK_EQ(keys, std::string("0 2 3 "));
}

TEST(DictionaryLoopKeepsWhatItHasShown) {
    start_game();
    add_collections();
    Sosig* s[3] = {sosig(), sosig(), sosig()};
    Map* d = map_of(s);
    int n = 0, keys = 0;
    for (auto [key, value] : *d) {
        const int before = key;
        CHECK(d->Remove(key));
        CHECK(key == before && value == s[n++]);
        keys += key;
    }
    CHECK(n == 3 && keys == 5 && d->size() == 0);
}

TEST(HashSetSkipsFreeSlots) {
    start_game();
    add_collections();
    using Set = il2::HashSet<int>;
    il2::Object* set = new_object(find("System.Collections.Generic.HashSet<System.Int32>"));
    il2::Array<Set::Slot>* slots = il2::new_array<Set::Slot>(4);
    for (int i = 0; i < 4; i++) slots->data()[i] = {i == 0 || i == 3 ? -1 : i, 0, i * 11};
    at<il2::Object*>(set, 24) = slots;
    at<int>(set, 32) = 2;
    at<int>(set, 36) = 4;
    auto* h = static_cast<Set*>(set);
    CHECK_EQ(h->size(), 2);
    int sum = 0;
    for (int v : *h) sum += v;
    CHECK_EQ(sum, 33);
}

TEST(CollectionsWithAnotherEntryLayoutAreRefused) {
    start_game();
    add_collections();
    find("System.Collections.Generic.Dictionary.Entry<TKey,TValue><System.Int32,Game.Sosig>")->fields[3]->offset = 40;
    il2::Object* map = new_object(find("System.Collections.Generic.Dictionary<System.Int32,Game.Sosig>"));
    at<int>(map, 32) = 1;
    auto walk = [&] {
        for (auto [key, value] : *static_cast<il2::Dictionary<int, Sosig*>*>(map)) (void)key, (void)value;
    };
    CHECK_THROWS(walk(), il2::Error);
}
