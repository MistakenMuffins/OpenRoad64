// The allocator behind all memory on the graphics card.
#include "range_allocator.hpp"

#include <map>
#include <random>

#include "../check_test.hpp"

int main() {
    {
        RangeAllocator ranges(100);
        const auto a = ranges.allocate(10, 1);
        const auto b = ranges.allocate(10, 16);
        expect(a == 0 && b == 16, "the next place that fits the alignment");
        expect(ranges.allocate(200, 1) == RangeAllocator::NO_SPACE, "too much gives NO_SPACE");
        ranges.free(a, 10);
        ranges.free(b, 10);
        expect(ranges.used() == 0 && ranges.allocate(100, 1) == 0, "freed neighbours become one again");
        ranges.grow(150);
        expect(ranges.allocate(50, 1) == 100, "more space at the end");
    }

    // Many random ones, compared with a list of who has what.
    std::mt19937 random(64);
    RangeAllocator ranges(1 << 20);
    std::map<std::uint64_t, std::uint64_t> taken;
    std::uint64_t used = 0;
    bool is_right = true;
    for (int i = 0; i < 200'000; i++) {
        if (random() % 5 < 3 || taken.empty()) {
            const std::uint64_t size = 1 + random() % 3000;
            const std::uint64_t alignment = std::uint64_t(1) << random() % 9;
            const std::uint64_t place = ranges.allocate(size, alignment);
            if (place == RangeAllocator::NO_SPACE) {
                continue;
            }
            const auto next = taken.lower_bound(place);
            is_right &= place % alignment == 0 && place + size <= ranges.size();
            is_right &= next == taken.end() || next->first >= place + size;
            is_right &= next == taken.begin() || std::prev(next)->first + std::prev(next)->second <= place;
            taken.emplace(place, size);
            used += size;
        } else {
            auto entry = taken.lower_bound(random() % (1 << 20));
            entry = entry == taken.end() ? taken.begin() : entry;
            ranges.free(entry->first, entry->second);
            used -= entry->second;
            taken.erase(entry);
        }
        is_right &= ranges.used() == used;
    }
    expect(is_right, "200000 random ones never overlap");
    for (const auto& [place, size] : taken) {
        ranges.free(place, size);
    }
    expect(ranges.allocate(1 << 20, 1) == 0, "all of it is free again in one piece");
    return finishTest("range_allocator_test");
}
