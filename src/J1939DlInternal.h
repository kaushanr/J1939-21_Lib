/*
 * J1939DlInternal.h
 *
 * Private definitions, monotonic timer helpers, and cross-module hooks shared
 * strictly inside src/. Not part of the public application API.
 */

#ifndef J1939DL_INTERNAL_H
#define J1939DL_INTERNAL_H

#ifndef J1939DL_INTERNAL_BUILD
#error "[API_USAGE_ERROR] J1939DlInternal.h is private to the J1939 library. Use J1939Dl.h instead."
#endif

#include <stddef.h>
#include "J1939Dl.h"
#include "J1939Platform.h"

/* Compile-time validation of J1939DlConfig.h overrides. */
#if J1939DL_TP_MAX_PACKETS < 2 || J1939DL_TP_MAX_PACKETS > 255
#error "J1939DL_TP_MAX_PACKETS must be between 2 and 255"
#endif
#if J1939DL_TX_QUEUE_SIZE < 1 || J1939DL_TX_QUEUE_SIZE > 254
#error "J1939DL_TX_QUEUE_SIZE must be between 1 and 254"
#endif
#if J1939DL_RX_QUEUE_SIZE < 1 || J1939DL_RX_QUEUE_SIZE > 255
#error "J1939DL_RX_QUEUE_SIZE must be between 1 and 255"
#endif
#if J1939DL_TP_MAX_RETRIES > 255
#error "J1939DL_TP_MAX_RETRIES must be between 0 and 255"
#endif
#if J1939DL_TP_DEFAULT_CTS_LIMIT < 2 || J1939DL_TP_DEFAULT_CTS_LIMIT > 255
#error "J1939DL_TP_DEFAULT_CTS_LIMIT must be between 2 and 255"
#endif

#define J1939DL_TX_INDEX_NONE   0xFFU
#define J1939DL_TX_PRIO_BINS    8U

#ifdef NDEBUG
#define J1939DL_ASSERT(expression) ((void)0)
#else
#define J1939DL_ASSERT(expression) \
        do { if (!(expression)) { j1939AssertionFailed(__FILE__, __LINE__); } } while (0)
#endif

static inline uint32_t j1939DlEnterCritical(void) {
    uint32_t state = j1939PlatformEnterCritical();
    J1939DL_SIGNAL_FENCE_ACQUIRE();
    return state;
}

static inline void j1939DlExitCritical(uint32_t state) {
    J1939DL_SIGNAL_FENCE_RELEASE();
    j1939PlatformExitCritical(state);
}

/* SAE J1939-21 Section 5.10.2.4 / 5.12.3 fixed timing parameters (ms). */
#define J1939DL_TP_TR_TOUT          200U
#define J1939DL_TP_T1_TOUT          750U
#define J1939DL_TP_T2_TOUT          1250U
#define J1939DL_TP_T3_TOUT          1250U
#define J1939DL_TP_T4_TOUT          1050U
#define J1939DL_TP_BAM_MIN_GAP_MS   50U
#define J1939DL_TP_BAM_MAX_GAP_MS   200U

typedef enum {
    J1939DL_TP_OK = 0,
    J1939DL_TP_INVALID_STATE,
    J1939DL_TP_PACKET_LIMIT,
    J1939DL_TP_QUEUE_FULL,
}J1939Dl_TpResult_t;

static inline bool setTimerAt(J1939Dl_Timer_t* timer, uint32_t startMs,
        uint32_t durationMs) {
    if (timer == NULL || durationMs == 0U) {
        return false;
    }
    timer->startMs = startMs;
    timer->durationMs = durationMs;
    timer->active = true;
    timer->elapsed = false;
    return true;
}

static inline bool setTimer(J1939Dl_Timer_t* timer, uint32_t durationMs) {
    return setTimerAt(timer, j1939PlatformGetTickMs(), durationMs);
}

static inline bool resetTimer(J1939Dl_Timer_t* timer) {
    if (timer == NULL || timer->durationMs == 0U) {
        return false;
    }
    timer->startMs = j1939PlatformGetTickMs();
    timer->active = true;
    timer->elapsed = false;
    return true;
}

static inline bool clearTimer(J1939Dl_Timer_t* timer) {
    if (timer == NULL) {
        return false;
    }
    timer->active = false;
    timer->elapsed = false;
    return true;
}

static inline bool hasTimerElapsed(J1939Dl_Timer_t* timer) {
    if (timer == NULL) {
        return false;
    }

    const bool active = timer->active;
    if (!active) {
        return false;
    }

    const uint32_t startMs = timer->startMs;
    const uint32_t durationMs = timer->durationMs;
    if (!timer->elapsed) {
        timer->elapsed = (uint32_t)(j1939PlatformGetTickMs() - startMs) >=
                durationMs;
    }
    return timer->elapsed;
}

static inline bool j1939DlIsValidPgn(uint32_t pgn) {
    if (pgn > 0x01FFFFU) {
        return false;
    }
    const uint8_t pf = (uint8_t)((pgn >> 8) & 0xFFU);
    if (pf < J1939DL_PDU2_BOUNDARY_MIN && (pgn & 0xFFU) != 0U) {
        return false;
    }
    return true;
}

/* Core callbacks (J1939DlCore.c) */
void j1939DlNotifyRxFrameComplete(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t sourceAddr, uint8_t destAddr, const uint8_t* data,
        uint16_t dataLength);
void j1939DlNotifyRxTpMsgComplete(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t sourceAddr, uint8_t destAddr, const uint8_t* data,
        uint16_t dataLength);
void j1939DlNotifyTxFrameResult(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t destAddr, J1939Dl_TxResult_t result);
void j1939DlNotifyTxTpMsgResult(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t destAddr, J1939Dl_TxResult_t result);

/* Queue helpers (J1939DlQueue.c) */
void j1939DlQueueReset(J1939Dl_Handle_t* handle);
void j1939DlQueueProcessTxConfirm(J1939Dl_Handle_t* handle);
J1939DL_NODISCARD J1939Dl_Status_t j1939DlEnqueueTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_t* frame);

/* PDU incoming frame router (J1939DlPdu.c) */
void j1939DlPduDispatchRxFrame(J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t rxData[8], uint8_t dlc);

/* RTS/CTS Transport Protocol (J1939DlTpRts.c) */
void j1939DlTpRtsReset(J1939Dl_Handle_t* handle);
void j1939DlTpRtsProcess(J1939Dl_Handle_t* handle);
void j1939DlTpRtsOnTxConfirm(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t destAddr, bool success, uint32_t txTimestampMs);
J1939Dl_Status_t j1939DlEnqueueTpRtsMsg(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t source, uint8_t destAddr, const uint8_t* data,
        uint16_t dataLength);
void j1939DlTpRtsCmRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        const uint8_t rxData[8]);
void j1939DlTpRtsDtRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        uint8_t sequence, const uint8_t data[7]);

/* BAM Transport Protocol (J1939DlTpBam.c) */
void j1939DlTpBamReset(J1939Dl_Handle_t* handle);
void j1939DlTpBamProcess(J1939Dl_Handle_t* handle);
void j1939DlTpBamOnTxConfirm(J1939Dl_Handle_t* handle, uint32_t pgn,
        bool success, uint32_t txTimestampMs);
J1939Dl_Status_t j1939DlEnqueueTpBamMsg(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t source, const uint8_t* data, uint16_t dataLength);
void j1939DlTpBamCmRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        const uint8_t rxData[8]);
void j1939DlTpBamDtRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        uint8_t sequence, const uint8_t data[7]);

#endif /* J1939DL_INTERNAL_H */
