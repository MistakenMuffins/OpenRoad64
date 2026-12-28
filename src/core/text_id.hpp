// Names for things that mods can add: "base:chain", "my_mod:chopper". The part before the colon is
// the mod it comes from, so two mods can't clash. Fixed choices of the engine are enums instead.
#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

constexpr std::size_t MAX_NAME_LENGTH = 32;  // of each part; names also become file names and packets

// Lower-case letters, digits and '_'. Safe as a file name and on every PC the same.
constexpr bool isSafeName(std::string_view name) {
    if (name.empty() || name.size() > MAX_NAME_LENGTH) {
        return false;
    }
    for (const char c : name) {
        if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '_') {
            return false;
        }
    }
    return true;
}

class TextId {
public:
    TextId() = default;  // names nothing

    // Null unless it is "mod:name" with two safe names.
    static std::optional<TextId> parse(std::string_view text) {
        const std::size_t colon = text.find(':');
        if (colon == std::string_view::npos || !isSafeName(text.substr(0, colon)) || !isSafeName(text.substr(colon + 1))) {
            return std::nullopt;
        }
        TextId id;
        id.m_text = text;
        return id;
    }

    const std::string& text() const { return m_text; }
    std::string_view mod() const { return std::string_view(m_text).substr(0, m_text.find(':')); }
    bool empty() const { return m_text.empty(); }
    auto operator<=>(const TextId&) const = default;

private:
    std::string m_text;
};

// Everything of one kind that the game and the mods bring along, such as all bikes. Each entry has
// a number for quick use during a race. Numbers depend on the order of loading, so they are never
// saved or sent: those use the TextId.
template <typename T>
class ContentList {
public:
    // False if the name is taken; the first one stays.
    bool add(const TextId& id, T value) {
        if (!m_numbers.emplace(id, static_cast<std::uint32_t>(m_entries.size())).second) {
            return false;
        }
        m_entries.push_back({id, std::move(value)});
        return true;
    }

    const T* find(const TextId& id) const {
        const auto found = m_numbers.find(id);
        return found == m_numbers.end() ? nullptr : &m_entries[found->second].value;
    }
    // For a mod that changes something that is already there.
    T* find(const TextId& id) { return const_cast<T*>(std::as_const(*this).find(id)); }

    // Without those that were added after it had this size. The others keep their numbers.
    void shrinkTo(std::size_t size) {
        while (m_entries.size() > size) {
            m_numbers.erase(m_entries.back().id);
            m_entries.pop_back();
        }
    }

    struct Entry {
        TextId id;
        T value;
    };
    std::optional<std::uint32_t> numberOf(const TextId& id) const {
        const auto found = m_numbers.find(id);
        return found == m_numbers.end() ? std::nullopt : std::optional(found->second);
    }
    const Entry& operator[](std::uint32_t number) const { return m_entries[number]; }
    std::size_t size() const { return m_entries.size(); }
    auto begin() const { return m_entries.begin(); }
    auto end() const { return m_entries.end(); }

private:
    std::vector<Entry> m_entries;
    std::map<TextId, std::uint32_t> m_numbers;
};
