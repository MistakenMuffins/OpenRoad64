// An array with one entry for each value of an enum:
//
//     EnumArray<float, BikePoint, BIKE_POINT_COUNT> depth;
//     depth[BikePoint::BODY] = 0;
#pragma once

#include <cstddef>

template <typename T, typename Enum, std::size_t COUNT>
struct EnumArray {
    T values[COUNT] = {};

    constexpr T& operator[](Enum which) { return values[static_cast<std::size_t>(which)]; }
    constexpr const T& operator[](Enum which) const { return values[static_cast<std::size_t>(which)]; }
    constexpr T* begin() { return values; }
    constexpr T* end() { return values + COUNT; }
    constexpr const T* begin() const { return values; }
    constexpr const T* end() const { return values + COUNT; }
    static constexpr std::size_t size() { return COUNT; }
};
