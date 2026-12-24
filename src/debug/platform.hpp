// The small things the debugging tools need from the operating system. One .cpp per system.
#pragma once

#include <ctime>

std::tm localTime(std::time_t time);
unsigned long processId();
unsigned long threadId();

// The name given with nameThisThread() (log.hpp), or else the thread's number.
const char* threadName();

bool debuggerAttached();
