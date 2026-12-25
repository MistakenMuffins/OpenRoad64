// How the processor calculates with floats. Whoever moves the race makes one of these first:
//
//     const ConsoleFloats float_mode;
//
// As on the console, results next to 0 (denormal numbers, below 1.2e-38) become 0, and everything is
// rounded to the nearest. Else a race could go differently from the original, or on a PC where a
// library or a driver has changed the setting for the thread. The old setting comes back at the end.
#pragma once

#include <cstdint>

#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#elif !defined(__aarch64__) || defined(_MSC_VER)
#error "Set the float mode for this processor here, or races won't be the same as on other PCs."
#endif

class ConsoleFloats {
public:
#if defined(_M_X64) || defined(__x86_64__)
    ConsoleFloats() : m_before(_mm_getcsr()) { _mm_setcsr(_MM_MASK_MASK | _MM_FLUSH_ZERO_ON | _MM_DENORMALS_ZERO_ON | _MM_ROUND_NEAREST); }
    ~ConsoleFloats() { _mm_setcsr(m_before); }
#else
    ConsoleFloats() {
        constexpr std::uint64_t FLUSH_TO_ZERO = 1 << 24;
        asm volatile("mrs %0, fpcr" : "=r"(m_before));
        asm volatile("msr fpcr, %0" : : "r"(FLUSH_TO_ZERO));
    }
    ~ConsoleFloats() { asm volatile("msr fpcr, %0" : : "r"(m_before)); }
#endif
    ConsoleFloats(const ConsoleFloats&) = delete;
    ConsoleFloats& operator=(const ConsoleFloats&) = delete;

private:
#if defined(_M_X64) || defined(__x86_64__)
    unsigned int m_before = 0;
#else
    std::uint64_t m_before = 0;
#endif
};
