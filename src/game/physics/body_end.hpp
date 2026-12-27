// The two ends of a body that lies on the ground: a rider's or that of a person on the road. See lying.hpp.
#pragma once

#include <cstdint>

#include "game/core/enum_array.hpp"

enum class BodyEnd : std::uint8_t { FEET, HEAD };
constexpr std::size_t BODY_END_COUNT = 2;
constexpr BodyEnd BODY_ENDS[] = {BodyEnd::FEET, BodyEnd::HEAD};
template <typename T>
using BodyEnds = EnumArray<T, BodyEnd, BODY_END_COUNT>;
