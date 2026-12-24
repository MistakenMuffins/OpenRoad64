#include "core/slot_list.hpp"

#include <map>
#include <random>
#include <string>

#include "../check_test.hpp"

// The list against a std::map that does the same, through many random changes.
void testRandomChanges() {
    SlotList<int> list;
    std::map<std::pair<unsigned, unsigned>, int> wanted;
    std::vector<Id<int>> all_ids;
    std::mt19937 random(64);
    bool same = true;
    for (int i = 0; i < 100'000; i++) {
        if (all_ids.empty() || random() % 5 < 3) {
            const Id<int> id = list.add(i);
            same = same && wanted.emplace(std::pair(id.index, id.generation), i).second;  // never an ID twice
            all_ids.push_back(id);
        } else {
            const Id<int> id = all_ids[random() % all_ids.size()];
            same = same && list.remove(id) == (wanted.erase({id.index, id.generation}) == 1);
        }
    }
    for (const Id<int> id : all_ids) {
        const auto found = wanted.find({id.index, id.generation});
        const int* const value = list.find(id);
        same = same && (value == nullptr ? found == wanted.end() : found != wanted.end() && found->second == *value);
    }
    std::size_t visited = 0;
    for (const auto [id, value] : list) {
        same = same && wanted.at({id.index, id.generation}) == value;
        visited++;
    }
    expect(same && visited == wanted.size() && list.size() == wanted.size(), "100000 random changes give the same as std::map");
}

int main() {
    SlotList<std::string> list;
    const Id<std::string> first = list.add("first");
    std::string* const place = list.find(first);
    for (int i = 0; i < 10'000; i++) {
        list.add("more");
    }
    expect(list.size() == 10'001, "10001 entries without a limit");
    expect(list.find(first) == place && *place == "first", "an entry stays where it is while others are added");

    list.remove(first);
    const Id<std::string> next = list.add("next");
    expect(next.index == first.index && list.find(first) == nullptr, "an old ID finds nothing, not the new entry in its slot");
    expect(!list.remove(first) && *list.find(next) == "next", "nor can it remove that one");
    expect(list.find({}) == nullptr && !Id<std::string>(), "the empty ID is nobody");

    SlotList<std::string> copy = list;
    *copy.find(next) = "changed";
    expect(*list.find(next) == "next", "a copy is separate");

    list.clear();
    expect(list.empty() && list.find(next) == nullptr, "clear() makes every ID old");

    SlotList<std::string> other_pc;
    other_pc.put({70, 5}, "far");
    expect(*other_pc.find({70, 5}) == "far" && other_pc.size() == 1, "put() uses the ID from another PC");
    other_pc.put({70, 6}, "newer");
    expect(other_pc.find({70, 5}) == nullptr && other_pc.size() == 1, "and replaces what was in the slot");
    expect(other_pc.add("own").index != 70, "add() keeps away from it");

    int sum = 0;
    SlotList<int> numbers;
    for (int i = 1; i <= 200; i++) {
        numbers.add(i);
    }
    for (auto [id, number] : numbers) {
        sum += number;
        numbers.remove(id);
    }
    expect(sum == 20'100 && numbers.empty(), "entries can be removed while going through them");
    testRandomChanges();
    return finishTest("slot_list_test");
}
