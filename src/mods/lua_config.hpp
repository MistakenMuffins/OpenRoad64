// Read before every file of Lua (see CMakeLists.txt), so Lua itself stays unchanged. These are
// settings that Lua leaves to whoever builds it.
#pragma once

// Lua takes both from the clock, but the same race must go the same way twice.
#define luai_makeseed(lua) 0x52523634u
#define l_randomizePivot() (~0u)

#ifdef OR64_COUNT_STEPS
// Lua only counts a script's own instructions. A text search or a sort is one instruction that can
// take hours, so these count too, in the checks that Lua makes on each round of them.
void countLibraryStep();
#define luai_likely(x) (x)
#define luai_unlikely(x) (countLibraryStep(), (x))
#endif
