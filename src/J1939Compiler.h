/**
 * @file J1939Compiler.h
 * @brief Centralized, @c \#ifndef-overridable toolchain portability layer.
 *
 *
 * Unsupported or proprietary toolchains can override any macro via compiler
 * flags (@c -D...) or a forced-include header (@c -include / @c --preinclude)
 * without modifying files inside @c src/.
 */

#ifndef J1939_COMPILER_H
#define J1939_COMPILER_H

#include <stdint.h>

/**
 * @defgroup j1939_compiler Compiler Portability Abstraction
 * @brief Overridable toolchain hooks for GCC, Clang, TI C2000, and custom compilers.
 * @{
 */

/* Targets without exact-width 8-bit integer (e.g., TI C2000 where CHAR_BIT == 16). */
#if defined(__TMS320C2000__) && !defined(UINT8_MAX) && !defined(J1939DL_CUSTOM_UINT8)
typedef uint_least8_t uint8_t;
#endif

#ifndef J1939DL_NODISCARD
#if defined(__GNUC__) || defined(__clang__)
/** @brief Compiler attribute warning callers who discard a status return value. */
#define J1939DL_NODISCARD __attribute__((warn_unused_result))
#else
/** @brief Compiler attribute warning callers who discard a status return value. */
#define J1939DL_NODISCARD
#endif
#endif

#ifndef J1939DL_PRAGMA_STR
#define J1939DL_PRAGMA_STR(x) _Pragma(#x)
#endif

#ifndef J1939DL_WEAK_DECL
#if defined(__GNUC__) || defined(__clang__)
#define J1939DL_WEAK_DECL(fn) __attribute__((weak))
#elif defined(__TI_COMPILER_VERSION__)
#define J1939DL_WEAK_DECL(fn) J1939DL_PRAGMA_STR(WEAK(fn))
#else
#define J1939DL_WEAK_DECL(fn)
#endif
#endif

#ifndef J1939DL_NOP
#if defined(__TI_COMPILER_VERSION__) && !defined(__GNUC__)
#define J1939DL_NOP() __asm(" NOP")
#elif defined(__GNUC__) || defined(__clang__)
#define J1939DL_NOP() __asm volatile ("nop")
#else
#define J1939DL_NOP() ((void)0)
#endif
#endif

#if !defined(J1939DL_SIGNAL_FENCE_ACQUIRE) && !defined(J1939DL_SIGNAL_FENCE_RELEASE)
#if !defined(__TI_COMPILER_VERSION__) && !defined(__STDC_NO_ATOMICS__)
#include <stdatomic.h>
#define J1939DL_SIGNAL_FENCE_ACQUIRE() atomic_signal_fence(memory_order_acquire)
#define J1939DL_SIGNAL_FENCE_RELEASE() atomic_signal_fence(memory_order_release)
#elif defined(__TI_COMPILER_VERSION__)
#define J1939DL_SIGNAL_FENCE_ACQUIRE() __asm(" ")
#define J1939DL_SIGNAL_FENCE_RELEASE() __asm(" ")
#else
#define J1939DL_SIGNAL_FENCE_ACQUIRE() ((void)0)
#define J1939DL_SIGNAL_FENCE_RELEASE() ((void)0)
#endif
#endif

#ifndef J1939DL_CTZ8
#if defined(__GNUC__) || defined(__clang__)
#define J1939DL_CTZ8(mask) ((uint8_t)__builtin_ctz((unsigned int)(mask)))
#else
static inline uint8_t j1939DlCtz8Fallback(uint8_t mask) {
    for (uint8_t bit = 0U; bit < 8U; bit++) {
        if ((mask & (uint8_t)(1U << bit)) != 0U) {
            return bit;
        }
    }
    return 0U;
}
#define J1939DL_CTZ8(mask) j1939DlCtz8Fallback(mask)
#endif
#endif

/** @} */

#endif /* J1939_COMPILER_H */
