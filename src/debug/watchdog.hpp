// Notices when the main loop hangs, and logs what every thread is doing at that moment.
#pragma once

#include "log.hpp"

#if OR64_DEV_TOOLS

// Watches until stopWatchdog(). A freeze is logged once, and again when the loop is back.
void startWatchdog(double seconds);
void stopWatchdog();

// The main loop calls this every turn, also in menus and while loading.
void reportAlive();

#else

inline void startWatchdog(double) {}
inline void stopWatchdog() {}
inline void reportAlive() {}

#endif
