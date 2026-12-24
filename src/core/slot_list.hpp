// A list without a fixed size whose entries keep their ID and their place in memory.
//
//     SlotList<Rider> riders;
//     const Id<Rider> id = riders.add(rider);
//     if (Rider* found = riders.find(id)) { ... }
//     for (auto [id, rider] : riders) { ... }
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

// Names one entry for good. A slot is used again after its entry is removed, but with the next
// generation, so an old ID finds nothing instead of the wrong entry.
template <typename T>
struct Id {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;  // 0 is nobody

    explicit operator bool() const { return generation != 0; }
    bool operator==(const Id&) const = default;
};

template <typename T>
class SlotList {
public:
    Id<T> add(T value) {
        std::uint32_t index;
        if (m_free.empty()) {
            index = m_slot_count;
            makeSlots(index + 1);
            m_free.pop_back();
        } else {
            index = m_free.back();
            m_free.pop_back();
        }
        Slot& slot = slotAt(index);
        slot.value = std::move(value);
        slot.used = true;
        m_size++;
        return {index, slot.generation};
    }

    // Puts an entry under an ID that another PC gave it, replacing what is in that slot. The caller
    // must have limited the index: every slot up to it takes memory.
    T& put(Id<T> id, T value) {
        makeSlots(id.index + 1);
        Slot& slot = slotAt(id.index);
        if (!slot.used) {
            std::erase(m_free, id.index);
            slot.used = true;
            m_size++;
        }
        slot.generation = id.generation;
        slot.value = std::move(value);
        return slot.value;
    }

    // False if it was gone already.
    bool remove(Id<T> id) {
        if (find(id) == nullptr) {
            return false;
        }
        Slot& slot = slotAt(id.index);
        slot.value = T();
        slot.used = false;
        slot.generation = slot.generation == UINT32_MAX ? 1 : slot.generation + 1;
        m_free.push_back(id.index);
        m_size--;
        return true;
    }

    void clear() {
        for (std::uint32_t index = m_slot_count; index-- > 0;) {
            remove(idAt(index));
        }
    }

    // Null if that entry is gone. The pointer stays good until the entry is removed, however many
    // are added.
    T* find(Id<T> id) { return const_cast<T*>(std::as_const(*this).find(id)); }
    const T* find(Id<T> id) const {
        if (id.index >= m_slot_count) {
            return nullptr;
        }
        const Slot& slot = slotAt(id.index);
        return slot.used && slot.generation == id.generation ? &slot.value : nullptr;
    }

    std::size_t size() const { return m_size; }
    bool empty() const { return m_size == 0; }

    // For arrays kept beside this list: every index is below slotCount().
    std::uint32_t slotCount() const { return m_slot_count; }
    // The ID in use at that place, or nobody.
    Id<T> idAt(std::uint32_t index) const {
        if (index >= m_slot_count || !slotAt(index).used) {
            return {};
        }
        return {index, slotAt(index).generation};
    }

    // Goes through the entries by index, so in the same order on every PC. Entries may be removed on
    // the way; those added on the way may or may not be visited.
    template <typename List, typename Value>
    class Iterator {
    public:
        struct Entry {
            Id<T> id;
            Value& value;
        };
        Iterator(List* list, std::uint32_t index) : m_list(list), m_index(index) { skipUnused(); }
        Entry operator*() const { return {m_list->idAt(m_index), m_list->slotAt(m_index).value}; }
        Iterator& operator++() {
            m_index++;
            skipUnused();
            return *this;
        }
        bool operator!=(std::nullptr_t) const { return m_index < m_list->m_slot_count; }

    private:
        void skipUnused() {
            while (m_index < m_list->m_slot_count && !m_list->slotAt(m_index).used) {
                m_index++;
            }
        }
        List* m_list;
        std::uint32_t m_index;
    };
    auto begin() { return Iterator<SlotList, T>(this, 0); }
    auto begin() const { return Iterator<const SlotList, const T>(this, 0); }
    std::nullptr_t end() const { return nullptr; }

private:
    struct Slot {
        T value{};
        std::uint32_t generation = 1;
        bool used = false;
    };

    // Slots come in blocks that never move. Plain vectors, so that a whole list can be copied.
    static constexpr std::uint32_t BLOCK_SIZE = 64;

    Slot& slotAt(std::uint32_t index) { return m_blocks[index / BLOCK_SIZE][index % BLOCK_SIZE]; }
    const Slot& slotAt(std::uint32_t index) const { return m_blocks[index / BLOCK_SIZE][index % BLOCK_SIZE]; }

    void makeSlots(std::uint32_t count) {
        while (m_blocks.size() * BLOCK_SIZE < count) {
            m_blocks.emplace_back(BLOCK_SIZE);
        }
        for (; m_slot_count < count; m_slot_count++) {
            m_free.push_back(m_slot_count);
        }
    }

    std::vector<std::vector<Slot>> m_blocks;
    std::vector<std::uint32_t> m_free;
    std::uint32_t m_slot_count = 0;
    std::size_t m_size = 0;
};
