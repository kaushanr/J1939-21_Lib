/**
 * @file J1939Dl.h
 * @brief Public application interface for the SAE J1939-21 Data Link Layer.
 * @author kaushanr
 *
 * All mutable state lives inside caller-owned @ref J1939Dl_Handle_t instances,
 * allowing multiple independent CAN buses with zero static/global library state
 * and zero dynamic allocation.
 *
 * @verbatim
 * |--------------|----------------------------------------------|------|
 * |  CAN Frame   |                J1939-21 PDU                  | Bits |
 * |--------------|----------------------------------------------|------|
 * | Header       | Priority (0 = highest, 7 = lowest)           |  3   |
 * | [29-bit Ext] |----------------------------------------------|------|
 * |              | PGN          | EDP (must be 0)               |  1   |
 * |              |              |-------------------------------|------|
 * |              |              | DP (Data Page)                |  1   |
 * |              |              |-------------------------------|------|
 * |              |              | PF         | PDU1   | PDU2    |  8   |
 * |              |              |            | 0..239 | 240..255|      |
 * |              |              |------------|--------|---------|------|
 * |              |              | PS         | DA     | GE      |  8   |
 * |              |----------------------------------------------|------|
 * |              | SA (Source Address)                          |  8   |
 * |--------------|----------------------------------------------|------|
 * | Data (DLC    | D0..D7: 0..8 generic payload bytes           |0..64 |
 * | 0..8 bytes)  | (Payloads > 8 bytes use TP.CM / TP.DT)       |      |
 * |--------------|----------------------------------------------|------|
 *
 * PGN notes:
 * - 18-bit value (EDP + DP + PF + PS), serialized as 24-bit with 6 leading 0s.
 * - PDU1 (PF < 240):  PS is Destination Address (DA); PGN low byte is 0x00.
 * - PDU2 (PF >= 240): PS is Group Extension (GE) and is part of the PGN.
 * @endverbatim
 */

#ifndef J1939DL_H
#define J1939DL_H

#include "J1939DlConfig.h"
#include "J1939DlTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup j1939dl_version Library Version
 * @brief Compile-time semantic versioning macros and runtime version accessors.
 * @{
 */

/** @brief Library semantic version major number. */
#define J1939DL_VERSION_MAJOR 1U
/** @brief Library semantic version minor number. */
#define J1939DL_VERSION_MINOR 0U
/** @brief Library semantic version patch number. */
#define J1939DL_VERSION_PATCH 0U
/** @brief SAE J1939-21 specification revision year targeted by this library. */
#define J1939DL_SPEC_YEAR     2006U

/** @brief Semantic version string. */
#define J1939DL_VERSION_STR "1.0.0"

/**
 * @brief Encode a semantic version triplet into a comparable integer.
 *
 * Intentionally avoids C type casts so the macro can be used inside @c \#if
 * preprocessor directives.
 */
#define J1939DL_VERSION_ENCODE(maj, min, pat) \
        (((maj) * 10000U) + ((min) * 100U) + (pat))

/** @brief Packed compile-time library version integer. */
#define J1939DL_VERSION \
        J1939DL_VERSION_ENCODE(J1939DL_VERSION_MAJOR, \
                J1939DL_VERSION_MINOR, \
                J1939DL_VERSION_PATCH)

/**
 * @brief Return the packed library version compiled into the binary/archive.
 *
 * Compare against @ref J1939DL_VERSION at startup to detect header-versus-archive
 * mismatches when linking against a prebuilt @c libj1939dl.a.
 *
 * @return Packed semantic version value (@ref J1939DL_VERSION).
 */
uint32_t j1939DlGetVersion(void);

/**
 * @brief Return the human-readable version string compiled into the binary/archive.
 *
 * @return Null-terminated version string (e.g., @c "1.0.0").
 */
const char* j1939DlGetVersionString(void);

/** @} */

/**
 * @defgroup j1939dl_lifecycle Lifecycle & Configuration
 * @brief Instance initialization, reset, address management, and diagnostics.
 * @{
 */

/**
 * @brief Initialize a J1939 instance handle with caller-supplied configuration.
 *
 * Zeroes the handle, validates configuration parameters, copies pools and
 * callbacks, and resets Transport Protocol sessions. If @c tpMaxRetries or
 * @c tpDefaultCtsLimit is @c 0, the compile-time default from @ref J1939DlConfig.h
 * is applied.
 *
 * @param[out] handle Handle instance to initialize. Must not be @c NULL.
 * @param[in]  config Initialization parameters. Must not be @c NULL, must not
 *                    use @ref J1939DL_GLOBAL_ADDRESS as @c sourceAddress, must
 *                    not set @c tpDefaultCtsLimit to @c 1, and must keep each
 *                    TP session pool pointer/count pair consistent.
 * @return @ref J1939DL_STATUS_OK on success, or @ref J1939DL_STATUS_INVALID_ARGUMENT
 *         if validation fails.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlInit(J1939Dl_Handle_t* handle,
        const J1939Dl_Config_t* config);

/**
 * @brief Reset runtime queues, diagnostic counters, and active TP sessions.
 *
 * Preserves the configured source address, TP limits, session pool bindings,
 * callbacks, and @c userCtx. No-op if @p handle is @c NULL or uninitialized.
 *
 * @param[in,out] handle Initialized J1939 instance handle.
 */
void j1939DlReset(J1939Dl_Handle_t* handle);

/**
 * @brief Update the local node source address of an initialized instance.
 *        Needed for dynamic address claiming on J1939-81 Network Protocol
 *
 * No-op if @p handle is @c NULL, uninitialized, or if @p address equals
 * @ref J1939DL_GLOBAL_ADDRESS.
 *
 * @param[in,out] handle  Initialized J1939 instance handle.
 * @param[in]     address New 8-bit source address (0..254).
 * @return @ref J1939DL_STATUS_OK on success, or @ref J1939DL_STATUS_INVALID_ARGUMENT
 *         if @p handle is @c NULL / uninitialized or @p address equals
 *         @ref J1939DL_GLOBAL_ADDRESS.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetSourceAddress(
        J1939Dl_Handle_t* handle, uint8_t address);

/**
 * @brief Read the local node source address of an instance.
 *
 * @param[in] handle J1939 instance handle.
 * @return The configured source address, or @ref J1939DL_GLOBAL_ADDRESS if
 *         @p handle is @c NULL or uninitialized.
 */
uint8_t j1939DlGetSourceAddress(const J1939Dl_Handle_t* handle);

/**
 * @brief Retrieve a thread/ISR-safe snapshot of queue overflow counters.
 *
 * @param[in]  handle      Initialized J1939 instance handle.
 * @param[out] diagnostics Destination structure for the diagnostic counts.
 * @return @ref J1939DL_STATUS_OK on success, or @ref J1939DL_STATUS_INVALID_ARGUMENT
 *         if @p handle is @c NULL / uninitialized or @p diagnostics is @c NULL.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlGetDiagnostics(
        const J1939Dl_Handle_t* handle, J1939Dl_Diagnostics_t* diagnostics);

/** @} */

/**
 * @defgroup j1939dl_scheduling Cooperative Processing / Scheduling
 * @brief Non-blocking superloop or RTOS task step functions.
 * @{
 */

/**
 * @brief Consume and process up to @p maxFrames queued incoming CAN frames.
 *
 * Acts as the main-loop consumer for the RX ring buffer fed by
 * @ref j1939DlEnqueueRxFrame (ISR producer), performs PDU1 destination filtering,
 * and routes frames to Transport Protocol handlers or @c rxCompleteCallback.
 *
 * @param[in,out] handle    Initialized J1939 instance handle.
 * @param[in]     maxFrames Maximum number of RX frames to dispatch in this call.
 * @return Number of frames actually processed (0 if @p handle is invalid or
 *         @p maxFrames is 0).
 */
uint8_t j1939DlProcessRx(J1939Dl_Handle_t* handle, uint8_t maxFrames);

/**
 * @brief Advance all active RTS/CTS and BAM Transport Protocol state machines.
 *
 * Evaluates protocol timers (T1-T4 and BAM inter-packet gap) and queues any
 * pending TP.CM / TP.DT frames. No-op if @p handle is @c NULL or uninitialized.
 *
 * @param[in,out] handle Initialized J1939 instance handle.
 */
void j1939DlProcessTp(J1939Dl_Handle_t* handle);

/**
 * @brief Consume and transmit up to @p maxFrames queued outgoing CAN frames.
 *
 * Acts as the consumer for the TX priority queue fed by @ref j1939DlEnqueueTxMsg.
 * Transmits via the link-time @ref j1939PlatformTransmit hook and stops early
 * if it returns @c false (e.g., hardware mailbox busy).
 *
 * @param[in,out] handle    Initialized J1939 instance handle.
 * @param[in]     maxFrames Maximum number of TX frames to attempt in this call.
 * @return Number of frames successfully transmitted (0 if @p handle is invalid,
 *         @p maxFrames is 0, or @ref j1939PlatformTransmit returns @c false).
 * @note Guarded against re-entrancy via an internal @c txInProgress flag; safe
 *       to call with @p maxFrames = @c 1 from a CAN TX-complete ISR when
 *       @c J1939Dl_Config_t::useHwTxConfirm is @c true (or when
 *       @c txServicedCallback is @c NULL / ISR-safe and does not enqueue
 *       multipacket TP messages).
 */
uint8_t j1939DlProcessTx(J1939Dl_Handle_t* handle, uint8_t maxFrames);

/**
 * @brief Execute one full cooperative processing cycle (RX, TP, then TX).
 *
 * Equivalent to calling @ref j1939DlProcessRx with @p maxRxFrames,
 * @ref j1939DlProcessTp, and @ref j1939DlProcessTx with @p maxTxFrames.
 * Passing @c 0 skips RX or TX for that cycle; values larger than the queue
 * capacity clamp safely to the number of available frames.
 * No-op if @p handle is @c NULL or uninitialized.
 *
 * @param[in,out] handle      Initialized J1939 instance handle.
 * @param[in]     maxRxFrames Maximum number of RX frames to process this call.
 * @param[in]     maxTxFrames Maximum number of TX frames to attempt this call.
 */
void j1939DlProcess(J1939Dl_Handle_t* handle, uint8_t maxRxFrames,
        uint8_t maxTxFrames);

/** @} */

/**
 * @defgroup j1939dl_frame_io Message I/O & Header Utilities
 * @brief Outgoing message enqueueing, ISR frame ingestion, and PGN decoding.
 * @{
 */

/**
 * @brief Enqueue an outgoing J1939-21 message (0..@ref J1939DL_TP_MAX_DATA_LENGTH bytes).
 *
 * Uses the handle's configured source address and dispatches internally:
 * - @p dataLength <= 8: packs a 29-bit extended CAN ID and enqueues a single
 *   frame into the TX priority queue (consumed by @ref j1939DlProcessTx).
 * - @p dataLength >= 9: routes to BAM when @p destAddr is
 *   @ref J1939DL_GLOBAL_ADDRESS or to RTS/CTS otherwise (supporting both PDU1
 *   and destination-specific PDU2 transfers per SAE J1939-21 Table 5).
 *
 * @param[in,out] handle     Initialized J1939 instance handle.
 * @param[in]     pgn        18-bit PGN (<= @c 0x01FFFF). For single-frame PDU1
 *                           (@c PF < 240), the low byte must be @c 0x00.
 * @param[in]     destAddr   Destination node address, or @ref J1939DL_GLOBAL_ADDRESS
 *                           for broadcast/BAM. Must be @ref J1939DL_GLOBAL_ADDRESS
 *                           for single-frame PDU2 messages.
 * @param[in]     priority   3-bit J1939 priority (0 = highest, 7 = lowest).
 *                           Ignored for multipacket TP transfers (which use 7).
 * @param[in]     data       Pointer to payload bytes (may be @c NULL only when
 *                           @p dataLength is @c 0).
 * @param[in]     dataLength Payload length in bytes (0..@ref J1939DL_TP_MAX_DATA_LENGTH).
 * @return @ref J1939DL_STATUS_OK on success, or an error status describing why
 *         the message could not be queued (invalid argument, busy, or queue full).
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlEnqueueTxMsg(J1939Dl_Handle_t* handle,
        uint32_t pgn, uint8_t destAddr, uint8_t priority,
        const uint8_t* data, uint16_t dataLength);

/**
 * @brief Copy a received CAN frame into the instance's RX ring buffer (RX producer).
 *
 * Enqueues incoming frames to be consumed later by @ref j1939DlProcessRx
 * (main-loop consumer).
 *
 * @param[in,out] handle   Initialized J1939 instance handle.
 * @param[in]     rxHeader Pointer to the received 29-bit extended CAN identifier.
 * @param[in]     rxData   Pointer to the received payload bytes (may be @c NULL
 *                         only when @p dlc is @c 0).
 * @param[in]     dlc      Data Length Code (0..8). Unused trailing bytes are
 *                         padded with @c 0xFF internally.
 * @return @ref J1939DL_STATUS_OK on success, @ref J1939DL_STATUS_QUEUE_FULL if the
 *         RX ring buffer is full, or @ref J1939DL_STATUS_INVALID_ARGUMENT on invalid input.
 * @note ISR-safe: intended to be called directly from a CAN RX interrupt handler.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlEnqueueRxFrame(J1939Dl_Handle_t* handle,
        const uint32_t* rxHeader, const uint8_t* rxData,
        uint8_t dlc);

/**
 * @brief Report a hardware CAN TX wire-ACK or abort event (TX confirm producer).
 *
 * Used only when @c J1939Dl_Config_t::useHwTxConfirm is @c true. Enqueues the
 * confirmation into an internal ring buffer drained by @ref j1939DlProcessTp
 * (or @ref j1939DlProcess), which fires @c txServicedCallback and re-anchors
 * TP timers to the @ref j1939PlatformGetTickMs value captured when this
 * function is called.
 *
 * @param[in,out] handle   Initialized J1939 instance handle.
 * @param[in]     txHeader 29-bit extended CAN ID reported by hardware.
 * @param[in]     success  @c true if ACKed on the bus, @c false if aborted/failed.
 * @return @ref J1939DL_STATUS_OK on success, @ref J1939DL_STATUS_NOT_READY if
 *         @c useHwTxConfirm is @c false, @ref J1939DL_STATUS_QUEUE_FULL if the
 *         confirmation ring is full, or @ref J1939DL_STATUS_INVALID_ARGUMENT.
 * @note ISR-safe: intended to be called from a CAN TX-complete ISR, TX Event
 *       FIFO handler, or OS TX-timestamp completion path.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlEnqueueTxConfirm(
        J1939Dl_Handle_t* handle, uint32_t txHeader, bool success);

/**
 * @brief Extract the 18-bit Parameter Group Number (PGN) from a 29-bit CAN ID.
 *
 * Masks out the PS (destination address) byte for PDU1 formats (@c PF < 240)
 * and preserves it as the Group Extension for PDU2 formats (@c PF >= 240).
 *
 * @param[in] header 29-bit J1939 CAN identifier.
 * @return Decoded 18-bit PGN (EDP, DP, PF, and PS/0).
 */
uint32_t j1939DlPgnFromHeader(uint32_t header);

/** @} */

/**
 * @defgroup j1939dl_messages Standard SAE J1939-21 Data Link Messages
 * @brief Builders for Request, Acknowledgment, and Proprietary A/A2/B PGNs.
 * @{
 */

/**
 * @brief Queue a Request PGN (59904 / 0x00EA00) frame.
 *
 * Sends a 3-byte priority-6 frame from the handle's local source address.
 *
 * @param[in,out] handle             Initialized J1939 instance handle.
 * @param[in]     destinationAddress Target address, or @ref J1939DL_GLOBAL_ADDRESS.
 * @param[in]     requestPGN         24-bit PGN value being requested (LSB first on wire).
 * @return @ref J1939DL_STATUS_OK on success, @ref J1939DL_STATUS_QUEUE_FULL, or
 *         @ref J1939DL_STATUS_INVALID_ARGUMENT.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetRequest(J1939Dl_Handle_t* handle,
        uint8_t destinationAddress, uint32_t requestPGN);

/**
 * @brief Queue a Positive Acknowledgment (PGN 59392 / control byte 0).
 *
 * Broadcasts an 8-byte priority-6 frame to @ref J1939DL_GLOBAL_ADDRESS.
 *
 * @param[in,out] handle             Initialized J1939 instance handle.
 * @param[in]     groupFunctionValue Group Function Value byte (byte 1).
 * @param[in]     requestedAddress   Address acknowledged (byte 4, 0..254; must not be @ref J1939DL_GLOBAL_ADDRESS).
 * @param[in]     requestedPGN       24-bit PGN acknowledged (bytes 5..7, LSB first).
 * @return @ref J1939DL_STATUS_OK on success, @ref J1939DL_STATUS_QUEUE_FULL, or
 *         @ref J1939DL_STATUS_INVALID_ARGUMENT.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetAck0(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN);

/**
 * @brief Queue a Negative Acknowledgment (PGN 59392 / control byte 1).
 *
 * Broadcasts an 8-byte priority-6 frame to @ref J1939DL_GLOBAL_ADDRESS.
 *
 * @param[in,out] handle             Initialized J1939 instance handle.
 * @param[in]     groupFunctionValue Group Function Value byte (byte 1).
 * @param[in]     requestedAddress   Address acknowledged (byte 4, 0..254; must not be @ref J1939DL_GLOBAL_ADDRESS).
 * @param[in]     requestedPGN       24-bit PGN acknowledged (bytes 5..7, LSB first).
 * @return @ref J1939DL_STATUS_OK on success, @ref J1939DL_STATUS_QUEUE_FULL, or
 *         @ref J1939DL_STATUS_INVALID_ARGUMENT.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetAck1(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN);

/**
 * @brief Queue an Access Denied Acknowledgment (PGN 59392 / control byte 2).
 *
 * Broadcasts an 8-byte priority-6 frame to @ref J1939DL_GLOBAL_ADDRESS.
 *
 * @param[in,out] handle             Initialized J1939 instance handle.
 * @param[in]     groupFunctionValue Group Function Value byte (byte 1).
 * @param[in]     requestedAddress   Address acknowledged (byte 4, 0..254; must not be @ref J1939DL_GLOBAL_ADDRESS).
 * @param[in]     requestedPGN       24-bit PGN acknowledged (bytes 5..7, LSB first).
 * @return @ref J1939DL_STATUS_OK on success, @ref J1939DL_STATUS_QUEUE_FULL, or
 *         @ref J1939DL_STATUS_INVALID_ARGUMENT.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetAck2(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN);

/**
 * @brief Queue a Cannot Respond Acknowledgment (PGN 59392 / control byte 3).
 *
 * Broadcasts an 8-byte priority-6 frame to @ref J1939DL_GLOBAL_ADDRESS.
 *
 * @param[in,out] handle             Initialized J1939 instance handle.
 * @param[in]     groupFunctionValue Group Function Value byte (byte 1).
 * @param[in]     requestedAddress   Address acknowledged (byte 4, 0..254; must not be @ref J1939DL_GLOBAL_ADDRESS).
 * @param[in]     requestedPGN       24-bit PGN acknowledged (bytes 5..7, LSB first).
 * @return @ref J1939DL_STATUS_OK on success, @ref J1939DL_STATUS_QUEUE_FULL, or
 *         @ref J1939DL_STATUS_INVALID_ARGUMENT.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetAck3(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN);

/**
 * @brief Send a Proprietary A message (PGN 61184 / 0x00EF00, DP 0, PDU1).
 *
 * Uses single-frame CAN for @p dataLength <= 8 bytes and Transport Protocol
 * (RTS/CTS or BAM if @p destinationAddress is @ref J1939DL_GLOBAL_ADDRESS) for
 * 9..@ref J1939DL_TP_MAX_DATA_LENGTH bytes.
 *
 * @param[in,out] handle             Initialized J1939 instance handle.
 * @param[in]     destinationAddress Target node address or @ref J1939DL_GLOBAL_ADDRESS.
 * @param[in]     data               Payload pointer (may be @c NULL only if @p dataLength is 0).
 * @param[in]     dataLength         Payload length in bytes (0..@ref J1939DL_TP_MAX_DATA_LENGTH).
 * @return @ref J1939DL_STATUS_OK on success, or an error status if queuing failed.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetProprietaryA(J1939Dl_Handle_t* handle,
        uint8_t destinationAddress, const uint8_t* data, uint16_t dataLength);

/**
 * @brief Send a Proprietary A2 message (PGN 126720 / 0x01EF00, DP 1, PDU1).
 *
 * Uses single-frame CAN for @p dataLength <= 8 bytes and Transport Protocol
 * (RTS/CTS or BAM if @p destinationAddress is @ref J1939DL_GLOBAL_ADDRESS) for
 * 9..@ref J1939DL_TP_MAX_DATA_LENGTH bytes.
 *
 * @param[in,out] handle             Initialized J1939 instance handle.
 * @param[in]     destinationAddress Target node address or @ref J1939DL_GLOBAL_ADDRESS.
 * @param[in]     data               Payload pointer (may be @c NULL only if @p dataLength is 0).
 * @param[in]     dataLength         Payload length in bytes (0..@ref J1939DL_TP_MAX_DATA_LENGTH).
 * @return @ref J1939DL_STATUS_OK on success, or an error status if queuing failed.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetProprietaryA2(J1939Dl_Handle_t* handle,
        uint8_t destinationAddress, const uint8_t* data, uint16_t dataLength);

/**
 * @brief Broadcast a Proprietary B message (PGN 65280..65535 / 0x00FFxx, PDU2).
 *
 * Uses single-frame CAN for @p dataLength <= 8 bytes and BAM Transport Protocol
 * for 9..@ref J1939DL_TP_MAX_DATA_LENGTH bytes.
 *
 * @param[in,out] handle         Initialized J1939 instance handle.
 * @param[in]     groupExtension PDU Specific byte selecting the Proprietary B PGN (0..255).
 * @param[in]     data           Payload pointer (may be @c NULL only if @p dataLength is 0).
 * @param[in]     dataLength     Payload length in bytes (0..@ref J1939DL_TP_MAX_DATA_LENGTH).
 * @return @ref J1939DL_STATUS_OK on success, or an error status if queuing failed.
 */
J1939DL_NODISCARD J1939Dl_Status_t j1939DlSetProprietaryB(J1939Dl_Handle_t* handle,
        uint8_t groupExtension, const uint8_t* data, uint16_t dataLength);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* J1939DL_H */
