// The buttons of a rider.
#pragma once

#include <cstdint>
#include <initializer_list>

// What a rider can hold down. The original's buttons, except the throttle.
enum class RideButton : std::uint8_t {
    BRAKE,
    WHEELIE,
    TAUNT,  // also: stay down longer after a crash
    NEXT_WEAPON,
    PUNCH,
    BACKHAND,  // with PUNCH: the weapon goes into the front wheel of the other bike
    KICK,
};
constexpr int RIDE_BUTTON_COUNT = 7;

// Some of them at once.
class RideButtons {
public:
    constexpr RideButtons() = default;  // none
    constexpr RideButtons(std::initializer_list<RideButton> buttons) {
        for (const RideButton button : buttons) {
            set(button, true);
        }
    }
    // From another PC, which may have sent anything.
    static constexpr RideButtons fromBits(std::uint8_t bits) {
        RideButtons buttons;
        buttons.m_bits = bits & ALL;
        return buttons;
    }

    constexpr bool has(RideButton button) const { return (m_bits & bitOf(button)) != 0; }
    constexpr void set(RideButton button, bool is_held) {
        m_bits = static_cast<std::uint8_t>(is_held ? m_bits | bitOf(button) : m_bits & ~bitOf(button));
    }
    constexpr std::uint8_t bits() const { return m_bits; }
    constexpr RideButtons operator&(RideButtons other) const { return fromBits(m_bits & other.m_bits); }  // in both
    constexpr RideButtons operator|(RideButtons other) const { return fromBits(m_bits | other.m_bits); }  // in either
    constexpr RideButtons operator^(RideButtons other) const { return fromBits(m_bits ^ other.m_bits); }  // in one of them
    constexpr bool operator==(const RideButtons&) const = default;

private:
    static constexpr std::uint8_t ALL = (1 << RIDE_BUTTON_COUNT) - 1;
    static constexpr std::uint8_t bitOf(RideButton button) { return static_cast<std::uint8_t>(1 << static_cast<int>(button)); }

    std::uint8_t m_bits = 0;
};
