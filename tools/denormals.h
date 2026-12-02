// Flush denormals to zero, as the plugin does (JUCE's ScopedNoDenormals), on
// Intel and on ARM (Apple Silicon), for the command-line tools and tests.
#pragma once
#include <cstdint>
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <xmmintrin.h>
inline void flushDenormals() { _mm_setcsr(_mm_getcsr() | 0x8040); }
#elif defined(__aarch64__) && !defined(_MSC_VER)
inline void flushDenormals() {
    uint64_t fpcr;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
    fpcr |= (uint64_t(1) << 24);   // FZ: flush to zero
    __asm__ __volatile__("msr fpcr, %0" : : "r"(fpcr));
}
#else
inline void flushDenormals() {}
#endif
