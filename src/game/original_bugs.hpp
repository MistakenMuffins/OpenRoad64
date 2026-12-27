// The switches for the original's bugs. The list is in original_bugs.inc. In the code:
//
//     if (world.bugs.has(OriginalBug::REAR_GROUND_TEST)) {
//         ...  // ORIGINAL BUG, kept: what goes wrong
//     } else {
//         ...  // what was meant
//     }
#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

enum class OriginalBug : std::uint8_t {
#define ORIGINAL_BUG(name, scope, group, is_on) name,
#include "original_bugs.inc"
#undef ORIGINAL_BUG
};

enum class BugScope : std::uint8_t { IN_RACE, LOOK_ONLY };
// The headings in the settings, in this order.
enum class BugGroup : std::uint8_t { TIRES, CRASHES, WALLS, RACE, CAMERA, LOOKS, SOUND };
constexpr int BUG_GROUP_COUNT = 7;

struct OriginalBugInfo {
    OriginalBug bug;
    std::string_view constant;  // "REAR_GROUND_TEST"
    BugScope scope;
    BugGroup group;
    bool is_on_by_default;
};
inline constexpr OriginalBugInfo ORIGINAL_BUGS[] = {
#define ORIGINAL_BUG(name, scope, group, is_on) {OriginalBug::name, #name, BugScope::scope, BugGroup::group, is_on},
#include "original_bugs.inc"
#undef ORIGINAL_BUG
};

// Which of the bugs are on.
class OriginalBugs {
public:
    constexpr OriginalBugs() = default;  // none

    // Those of one scope that are on unless somebody changes it.
    static constexpr OriginalBugs defaults(BugScope scope) {
        OriginalBugs bugs;
        for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
            bugs.set(info.bug, info.scope == scope && info.is_on_by_default);
        }
        return bugs;
    }
    static constexpr OriginalBugs defaults() {
        OriginalBugs bugs;
        for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
            bugs.set(info.bug, info.is_on_by_default);
        }
        return bugs;
    }
    // Those of one scope as they are here.
    constexpr OriginalBugs only(BugScope scope) const { return fromBits(m_bits, scope); }
    // From another PC, which may have sent anything: bits without a bug of that scope are dropped.
    static constexpr OriginalBugs fromBits(std::uint64_t bits, BugScope scope) {
        OriginalBugs bugs;
        for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
            bugs.set(info.bug, info.scope == scope && (bits & bitOf(info.bug)) != 0);
        }
        return bugs;
    }

    constexpr bool has(OriginalBug bug) const { return (m_bits & bitOf(bug)) != 0; }
    constexpr void set(OriginalBug bug, bool is_on) { m_bits = is_on ? m_bits | bitOf(bug) : m_bits & ~bitOf(bug); }
    constexpr std::uint64_t bits() const { return m_bits; }  // for sending; only between same versions
    constexpr bool operator==(const OriginalBugs&) const = default;

private:
    static constexpr std::uint64_t bitOf(OriginalBug bug) { return std::uint64_t(1) << static_cast<int>(bug); }

    std::uint64_t m_bits = 0;
};
static_assert(std::size(ORIGINAL_BUGS) <= 64);

std::string settingName(OriginalBug bug);  // "rear_ground_test"
std::optional<OriginalBug> findBug(std::string_view setting_name);
