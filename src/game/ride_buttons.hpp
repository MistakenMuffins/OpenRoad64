// The buttons of a rider.
#pragma once

#include <cstdint>
#include <initializer_list>

// What a rider can hold down. The original's buttons, except the throttle, and ours.
enum class RideButton : std::uint8_t {
    BRAKE,
    WHEELIE,
    TAUNT,  // also: stay down longer after a crash
    NEXT_WEAPON,
    PUNCH,
    BACKHAND,  // with PUNCH: the weapon goes into the front wheel of the other bike
    KICK,
    LIGHTS,  // each press switches those of his bike. The original has none
};
constexpr int RIDE_BUTTON_COUNT = 8;

// Some of them at once. There is room for 16: more need a wider Bits, and INPUT_BYTES in net/messages.cpp.
class RideButtons {
public:
    using Bits = std::uint16_t;

    constexpr RideButtons() = default;  // none
    constexpr RideButtons(std::initializer_list<RideButton> buttons) {
        for (const RideButton button : buttons) {
            set(button, true);
        }
    }
    // From another PC, which may have sent anything.
    static constexpr RideButtons fromBits(Bits bits) {
        RideButtons buttons;
        buttons.m_bits = bits & ALL;
        return buttons;
    }

    constexpr bool has(RideButton button) const { return (m_bits & bitOf(button)) != 0; }
    constexpr void set(RideButton button, bool is_held) {
        m_bits = static_cast<Bits>(is_held ? m_bits | bitOf(button) : m_bits & ~bitOf(button));
    }
    constexpr Bits bits() const { return m_bits; }
    constexpr RideButtons operator&(RideButtons other) const { return fromBits(static_cast<Bits>(m_bits & other.m_bits)); }  // in both
    constexpr RideButtons operator|(RideButtons other) const { return fromBits(static_cast<Bits>(m_bits | other.m_bits)); }  // in either
    constexpr RideButtons operator^(RideButtons other) const { return fromBits(static_cast<Bits>(m_bits ^ other.m_bits)); }  // in one of them
    constexpr bool operator==(const RideButtons&) const = default;

private:
    static constexpr Bits ALL = (1 << RIDE_BUTTON_COUNT) - 1;
    static constexpr Bits bitOf(RideButton button) { return static_cast<Bits>(1 << static_cast<int>(button)); }

    Bits m_bits = 0;
};

// Whether it goes down in this step.
constexpr bool isPressed(RideButton button, RideButtons before, RideButtons now) { return now.has(button) && !before.has(button); }
