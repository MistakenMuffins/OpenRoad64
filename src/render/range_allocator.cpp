#include "range_allocator.hpp"

#include <iterator>

#include "debug/check.hpp"

std::uint64_t RangeAllocator::allocate(std::uint64_t size, std::uint64_t alignment) {
    CHECK(size > 0 && alignment > 0, "a range without a size", size, alignment);
    for (auto found = m_gaps_by_size.lower_bound({size, 0}); found != m_gaps_by_size.end(); ++found) {
        const auto [gap_size, gap_offset] = *found;
        const std::uint64_t offset = (gap_offset + alignment - 1) / alignment * alignment;
        const std::uint64_t skipped = offset - gap_offset;
        if (skipped + size > gap_size) {
            continue;
        }
        removeGap(m_gaps.find(gap_offset));
        if (skipped > 0) {
            addGap(gap_offset, skipped);
        }
        if (skipped + size < gap_size) {
            addGap(offset + size, gap_size - skipped - size);
        }
        m_used += size;
        return offset;
    }
    return NO_SPACE;
}

void RangeAllocator::free(std::uint64_t offset, std::uint64_t size) {
    CHECK(size > 0 && offset + size <= m_size && size <= m_used, "a range that was never given out", offset, size);
    m_used -= size;
    // Join it with the gaps on both sides.
    auto after = m_gaps.lower_bound(offset);
    if (after != m_gaps.end()) {
        CHECK(offset + size <= after->first, "freed twice", offset, size);
        if (offset + size == after->first) {
            size += after->second;
            const auto joined = after++;
            removeGap(joined);
        }
    }
    if (after != m_gaps.begin()) {
        const auto before = std::prev(after);
        CHECK(before->first + before->second <= offset, "freed twice", offset, size);
        if (before->first + before->second == offset) {
            offset = before->first;
            size += before->second;
            removeGap(before);
        }
    }
    addGap(offset, size);
}

void RangeAllocator::grow(std::uint64_t new_size) {
    if (new_size <= m_size) {
        return;
    }
    const std::uint64_t old_size = m_size;
    m_size = new_size;
    m_used += new_size - old_size;  // free() takes it off again
    free(old_size, new_size - old_size);
}

void RangeAllocator::addGap(std::uint64_t offset, std::uint64_t size) {
    m_gaps.emplace(offset, size);
    m_gaps_by_size.emplace(size, offset);
}

void RangeAllocator::removeGap(std::map<std::uint64_t, std::uint64_t>::iterator gap) {
    m_gaps_by_size.erase({gap->second, gap->first});
    m_gaps.erase(gap);
}
