// Hands out ranges of something long, such as a block of memory or a big buffer, and takes them back.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <utility>

class RangeAllocator {
public:
    static constexpr std::uint64_t NO_SPACE = UINT64_MAX;

    explicit RangeAllocator(std::uint64_t size = 0) { grow(size); }

    // Takes the smallest gap that is large enough. Returns where the range starts, or NO_SPACE.
    std::uint64_t allocate(std::uint64_t size, std::uint64_t alignment = 1);
    // With the numbers it was allocated with.
    void free(std::uint64_t offset, std::uint64_t size);
    // Makes the whole longer. What is allocated stays where it is.
    void grow(std::uint64_t new_size);

    std::uint64_t size() const { return m_size; }
    std::uint64_t used() const { return m_used; }

private:
    void addGap(std::uint64_t offset, std::uint64_t size);
    void removeGap(std::map<std::uint64_t, std::uint64_t>::iterator gap);

    std::uint64_t m_size = 0;
    std::uint64_t m_used = 0;
    std::map<std::uint64_t, std::uint64_t> m_gaps;                   // offset, size
    std::set<std::pair<std::uint64_t, std::uint64_t>> m_gaps_by_size;  // size, offset
};
