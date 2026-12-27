// The original's credits: who made Road Rash 64. They are read from the player's ROM, like its pictures.
#pragma once

#include <string>
#include <vector>

#include "rom_data.hpp"

struct CreditLine {
    std::string left, right;  // two columns
    bool is_large = false;    // its letters
    bool is_heading = false;  // the left column isn't smaller than the right one
    float gap = 0;            // more room below, in lines; less than 0: less
};

// Throws DamagedData.
std::vector<CreditLine> convertCredits(RomBytes rom);
