// SHA-256, to tell whether two PCs have the same mod.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

std::array<std::uint8_t, 32> sha256(std::string_view data);
