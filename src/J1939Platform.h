/**
 * @file J1939Platform.h
 * @brief Platform BSP contract (link-time dependency inversion).
 *
 * Implement these functions in your target BSP/platform layer
 * or in unit-test mocks to integrate the J1939-21 Data Link Layer.
 *
 * @note Behavioral invariants required of all implementations:
 *       1. @ref j1939PlatformEnterCritical and @ref j1939PlatformExitCritical must be
 *          ISR-callable, non-blocking, and support nested save/restore semantics.
 *       2. @ref j1939PlatformGetTickMs must return a monotonic millisecond counter
 *          wrapping cleanly modulo 2^32 with no blocking or side effects.
 *       3. @ref j1939PlatformTransmit must be non-blocking, returning @c true
 *          only when the frame is accepted by the CAN hardware mailbox and
 *          @c false if busy or unavailable. Multi-bus targets may route by
 *          comparing @p handle.
 *       4. @ref j1939PlatformLock and @ref j1939PlatformUnlock are optional
 *          thread-context recursive mutex hooks (never called from ISRs).
 *          Weak no-op defaults are supplied for bare-metal / single-threaded
 *          targets.
 */

#ifndef J1939_PLATFORM_H
#define J1939_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>
#include "J1939DlTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup j1939_platform Platform Interface
 * @brief Link-time hardware abstraction hooks supplied by the platform/BSP.
 * @{
 */

/**
 * @brief Enter a critical section and save the previous interrupt/lock state.
 *
 * Disable or mask interrupts (or acquire an ISR-safe lock) so shared queue and
 * handle state cannot be preempted by concurrent main-loop or ISR accesses,
 * returning the previous state token for later restoration.
 *
 * @return Opaque state token representing the previous interrupt/lock state,
 *         later passed back to @ref j1939PlatformExitCritical.
 * @note Must be ISR-callable, non-blocking, and support nesting. The library
 *       adds C11 acquire/release compiler fences automatically around calls to
 *       this hook.
 */
uint32_t j1939PlatformEnterCritical(void);

/**
 * @brief Exit a critical section and restore the saved interrupt/lock state.
 *
 * Restores the interrupt or lock state returned by the matching call to
 * @ref j1939PlatformEnterCritical.
 *
 * @param[in] state State token previously returned by @ref j1939PlatformEnterCritical.
 * @note Must be ISR-callable, non-blocking, and support nested calls (must not
 *       unconditionally re-enable interrupts if they were already disabled on
 *       entry).
 */
void j1939PlatformExitCritical(uint32_t state);

/**
 * @brief Return the current monotonic system tick in milliseconds.
 *
 * Provides the time base for Transport Protocol timers (T1-T4 and BAM
 * inter-packet spacing), such as a BSP hardware timer tick or an RTOS tick
 * converted to milliseconds.
 *
 * @return Free-running 32-bit monotonic millisecond count.
 * @note Must be non-blocking, side-effect-free, and ISR-safe.
 */
uint32_t j1939PlatformGetTickMs(void);

/**
 * @brief Transmit a single 29-bit extended CAN frame via the platform/BSP driver.
 *
 * Called by @ref j1939DlProcessTx for the highest-priority queued outgoing frame.
 * Multi-bus implementations can select the target CAN peripheral by comparing
 * @p handle against their allocated @ref J1939Dl_Handle_t instances.
 * Passive/listen-only buses may simply return @c false.
 *
 * @param[in] handle Instance handle originating the frame.
 * @param[in] header 29-bit extended CAN identifier.
 * @param[in] data   Pointer to the payload bytes to transmit (8-byte buffer).
 * @param[in] dlc    Data Length Code (0..8).
 * @return @c true if accepted by the CAN hardware, or @c false if busy/unavailable.
 * @note Must be non-blocking.
 */
bool j1939PlatformTransmit(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc);

/**
 * @brief Acquire an optional per-handle recursive mutex for TP session safety.
 *
 * Called from thread/task context around Transport Protocol pool operations
 * (@ref j1939DlProcessTp, TP handling inside @ref j1939DlProcessRx, TP enqueue
 * inside @ref j1939DlEnqueueTxMsg, and @ref j1939DlReset). Never called from
 * @ref j1939DlEnqueueRxFrame or @ref j1939DlProcessTx.
 *
 * @param[in] handle Instance handle being locked.
 * @note Must support recursion so application callbacks may safely call
 *       @ref j1939DlEnqueueTxMsg. Optional override: @c J1939DlCore.c provides
 *       a weak no-op default for bare-metal single-threaded targets.
 */
void j1939PlatformLock(const J1939Dl_Handle_t* handle);

/**
 * @brief Release the optional per-handle recursive mutex acquired by @ref j1939PlatformLock.
 *
 * @param[in] handle Instance handle being unlocked.
 * @note Optional override: @c J1939DlCore.c provides a weak no-op default for
 *       bare-metal single-threaded targets.
 */
void j1939PlatformUnlock(const J1939Dl_Handle_t* handle);

/**
 * @brief Handle a failed internal @c J1939DL_ASSERT check.
 *
 * Invoked by the library if an internal assertion expression evaluates to
 * false. Implementations typically log the fault location, enter a safe state,
 * halt for a debugger, or fail the active unit test.
 *
 * @param[in] file Source file name where the assertion failed (@c __FILE__).
 * @param[in] line Source line number where the assertion failed (@c __LINE__).
 * @note Optional override: @c J1939DlCore.c provides a default
 *       @c __attribute__((weak)) implementation that BSPs or test
 *       harnesses may override at link time.
 */
void j1939AssertionFailed(const char* file, uint32_t line);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* J1939_PLATFORM_H */
