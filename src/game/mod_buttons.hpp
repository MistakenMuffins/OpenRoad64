// The buttons that mods have added, and which of them a rider holds. Each has a number: its place in Content::mod_inputs.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

constexpr std::size_t MAX_MOD_INPUTS = 4096;  // of all mods together: only against nonsense

class ModButtons {
public:
    static constexpr std::size_t MOST_BYTES = MAX_MOD_INPUTS / 8;

    // From another PC, which may have sent anything.
    static ModButtons fromBytes(std::span<const std::uint8_t> bytes) {
        ModButtons buttons;
        buttons.m_bytes.assign(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(std::min(bytes.size(), MOST_BYTES)));
        buttons.tidy();
        return buttons;
    }

    bool has(std::size_t button) const { return button / 8 < m_bytes.size() && (m_bytes[button / 8] >> button % 8 & 1) != 0; }
    void press(std::size_t button) {
        m_bytes.resize(std::max(m_bytes.size(), button / 8 + 1));
        m_bytes[button / 8] |= static_cast<std::uint8_t>(1 << button % 8);
    }
    bool isEmpty() const { return m_bytes.empty(); }
    // Eight in each, up to the last that is held.
    std::span<const std::uint8_t> bytes() const { return m_bytes; }

    void add(const ModButtons& others) {
        m_bytes.resize(std::max(m_bytes.size(), others.m_bytes.size()));
        for (std::size_t i = 0; i < others.m_bytes.size(); i++) {
            m_bytes[i] |= others.m_bytes[i];
        }
    }
    void remove(const ModButtons& others) {
        for (std::size_t i = 0; i < std::min(m_bytes.size(), others.m_bytes.size()); i++) {
            m_bytes[i] &= static_cast<std::uint8_t>(~others.m_bytes[i]);
        }
        tidy();
    }
    // Only the first so many.
    void keepFirst(std::size_t count) {
        if (m_bytes.size() > count / 8) {
            m_bytes.resize(count / 8 + 1);
            m_bytes.back() &= static_cast<std::uint8_t>((1 << count % 8) - 1);
            tidy();
        }
    }
    bool operator==(const ModButtons&) const = default;

private:
    // The same buttons are always the same bytes.
    void tidy() {
        while (!m_bytes.empty() && m_bytes.back() == 0) {
            m_bytes.pop_back();
        }
    }

    std::vector<std::uint8_t> m_bytes;  // empty if none is held, so that it costs nothing without such mods
};
