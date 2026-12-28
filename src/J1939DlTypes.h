/**
 * @file J1939DlTypes.h
 * @brief Public data structures, protocol constants, status codes, callback typedefs,
 *        and instance handle definitions for the SAE J1939-21 Data Link Layer.
 */

#ifndef J1939DL_TYPES_H
#define J1939DL_TYPES_H

#include <stdbool.h>
#include "J1939Compiler.h"
#include "J1939DlConfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup j1939dl_constants Protocol Constants & Macros
 * @brief Compiler attributes, PDU format boundaries, addresses, standard PGNs, and helper macros.
 * @{
 */

/* PDU Format (PF) boundaries */
#define J1939DL_PDU1_BOUNDARY_MIN   0U          /**< Lowest PDU1 (destination-specific) PF value. */
#define J1939DL_PDU1_BOUNDARY_MAX   239U        /**< Highest PDU1 (destination-specific) PF value. */
#define J1939DL_PDU2_BOUNDARY_MIN   240U        /**< Lowest PDU2 (group-extension / broadcast) PF value. */
#define J1939DL_PDU2_BOUNDARY_MAX   255U        /**< Highest PDU2 (group-extension / broadcast) PF value. */

/** @brief Broadcast destination address (all nodes). */
#define J1939DL_GLOBAL_ADDRESS      255U

/* SAE J1939-21 Data Link Layer PGNs */
#define J1939DL_PGN_REQUEST         0x00EA00U   /**< Request PGN (59904). */
#define J1939DL_PGN_ACKNOWLEDGMENT  0x00E800U   /**< Acknowledgment PGN (59392). */
#define J1939DL_PGN_PROPRIETARY_A   0x00EF00U   /**< Proprietary A PGN (61184, DP 0, PDU1). */
#define J1939DL_PGN_PROPRIETARY_A2  0x01EF00U   /**< Proprietary A2 PGN (126720, DP 1, PDU1). */
#define J1939DL_PGN_PROPRIETARY_B   0x00FF00U   /**< Proprietary B base PGN (65280..65535, PDU2). */
#define J1939DL_PGN_REQUEST2        0x00C900U   /**< Request2 PGN (51456, optional). */
#define J1939DL_PGN_TRANSFER        0x00CA00U   /**< Transfer PGN (51712, optional). */
#define J1939DL_PGN_TP_CM           0x00EC00U   /**< Transport Protocol Connection Management PGN (60416). */
#define J1939DL_PGN_TP_DT           0x00EB00U   /**< Transport Protocol Data Transfer PGN (60160). */

/* 29-bit SAE J1939-21 CAN identifier field shifts, masks, and helpers */
#define J1939DL_CAN_ID_MAX      0x1FFFFFFFU     /**< Maximum valid 29-bit extended CAN identifier. */

#define J1939DL_HDR_SA_SHIFT    0U              /**< Source Address bit offset. */
#define J1939DL_HDR_SA_MASK     0xFFU           /**< Source Address field mask (8 bits). */
#define J1939DL_HDR_PS_SHIFT    8U              /**< PDU Specific bit offset. */
#define J1939DL_HDR_PS_MASK     0xFFU           /**< PDU Specific field mask (8 bits). */
#define J1939DL_HDR_PF_SHIFT    16U             /**< PDU Format bit offset. */
#define J1939DL_HDR_PF_MASK     0xFFU           /**< PDU Format field mask (8 bits). */
#define J1939DL_HDR_DP_SHIFT    24U             /**< Data Page bit offset. */
#define J1939DL_HDR_DP_MASK     0x01U           /**< Data Page field mask (1 bit). */
#define J1939DL_HDR_EDP_SHIFT   25U             /**< Extended Data Page bit offset. */
#define J1939DL_HDR_EDP_MASK    0x01U           /**< Extended Data Page field mask (1 bit). */
#define J1939DL_HDR_PRIO_SHIFT  26U             /**< Priority bit offset. */
#define J1939DL_HDR_PRIO_MASK   0x07U           /**< Priority field mask (3 bits). */

/** @brief Extract the Source Address (bits 0..7) from a 29-bit CAN ID. */
#define J1939DL_HDR_GET_SA(hdr) \
        ((uint8_t)(((hdr) >> J1939DL_HDR_SA_SHIFT) & J1939DL_HDR_SA_MASK))
/** @brief Extract the PDU Specific field (bits 8..15) from a 29-bit CAN ID. */
#define J1939DL_HDR_GET_PS(hdr) \
        ((uint8_t)(((hdr) >> J1939DL_HDR_PS_SHIFT) & J1939DL_HDR_PS_MASK))
/** @brief Extract the PDU Format field (bits 16..23) from a 29-bit CAN ID. */
#define J1939DL_HDR_GET_PF(hdr) \
        ((uint8_t)(((hdr) >> J1939DL_HDR_PF_SHIFT) & J1939DL_HDR_PF_MASK))
/** @brief Extract the Data Page bit (bit 24) from a 29-bit CAN ID. */
#define J1939DL_HDR_GET_DP(hdr) \
        ((uint8_t)(((hdr) >> J1939DL_HDR_DP_SHIFT) & J1939DL_HDR_DP_MASK))
/** @brief Extract the Extended Data Page bit (bit 25) from a 29-bit CAN ID. */
#define J1939DL_HDR_GET_EDP(hdr) \
        ((uint8_t)(((hdr) >> J1939DL_HDR_EDP_SHIFT) & J1939DL_HDR_EDP_MASK))
/** @brief Extract the 3-bit Priority (bits 26..28) from a 29-bit CAN ID. */
#define J1939DL_HDR_GET_PRIO(hdr) \
        ((uint8_t)(((hdr) >> J1939DL_HDR_PRIO_SHIFT) & J1939DL_HDR_PRIO_MASK))

/**
 * @brief Pack J1939-21 header fields into a 29-bit extended CAN ID (EDP = 0).
 * @param prio 3-bit priority (0 = highest, 7 = lowest).
 * @param dp   1-bit Data Page (0 or 1).
 * @param pf   8-bit PDU Format.
 * @param ps   8-bit PDU Specific (Destination Address or Group Extension).
 * @param sa   8-bit Source Address.
 */
#define J1939DL_HDR_SET(prio, dp, pf, ps, sa) \
        ((((uint32_t)(prio) & J1939DL_HDR_PRIO_MASK) << J1939DL_HDR_PRIO_SHIFT) | \
        (((uint32_t)(dp)    & J1939DL_HDR_DP_MASK)   << J1939DL_HDR_DP_SHIFT)   | \
        (((uint32_t)(pf)    & J1939DL_HDR_PF_MASK)   << J1939DL_HDR_PF_SHIFT)   | \
        (((uint32_t)(ps)    & J1939DL_HDR_PS_MASK)   << J1939DL_HDR_PS_SHIFT)   | \
        (((uint32_t)(sa)    & J1939DL_HDR_SA_MASK)   << J1939DL_HDR_SA_SHIFT))

/**
 * @brief Convenience macro to build a @ref J1939Dl_RtsPool_t from a static array.
 * @param arr Static array of @ref J1939Dl_TpRtsSession_t objects.
 */
#define J1939DL_RTS_POOL(arr) \
        ((J1939Dl_RtsPool_t){ \
            .sessions = (arr), \
            .count = (uint8_t)(sizeof(arr) / sizeof((arr)[0])) \
        })

/**
 * @brief Convenience macro to build a @ref J1939Dl_BamPool_t from a static array.
 * @param arr Static array of @ref J1939Dl_TpBamSession_t objects.
 */
#define J1939DL_BAM_POOL(arr) \
        ((J1939Dl_BamPool_t){ \
            .sessions = (arr), \
            .count = (uint8_t)(sizeof(arr) / sizeof((arr)[0])) \
        })

/** @} */

/**
 * @defgroup j1939dl_types Public Types & Configuration
 * @brief Status codes, callbacks, single-frame PDU, pool descriptors, and init config.
 * @{
 */

/** @brief TP.CM control byte values (SAE J1939-21 Figure 15). */
typedef enum {
    J1939DL_TPCM_NONE = 0,      /**< No control message pending. */
    J1939DL_TPCM_RTS = 16,      /**< Request To Send. */
    J1939DL_TPCM_CTS = 17,      /**< Clear To Send. */
    J1939DL_TPCM_EOM_ACK = 19,  /**< End of Message Acknowledgment. */
    J1939DL_TPCM_BAM = 32,      /**< Broadcast Announce Message. */
    J1939DL_TPCM_ABORT = 255,   /**< Connection Abort. */
}J1939Dl_TpcmControlByte_t;

/** @brief TP.Conn_Abort reason codes (SAE J1939-21 Table 7). */
typedef enum {
    J1939DL_ABORT_NONE = 0,             /**< No abort active. */
    J1939DL_ABORT_OPEN_SESSION = 1,     /**< Already in one or more connection-managed sessions. */
    J1939DL_ABORT_RESOURCES = 2,        /**< System resources needed for another task. */
    J1939DL_ABORT_TIMEOUT = 3,          /**< A timeout occurred. */
}J1939Dl_TpcmAbortReason_t;

/** @brief Status codes returned by J1939 API functions. */
typedef enum {
    J1939DL_STATUS_OK = 0,              /**< Operation succeeded. */
    J1939DL_STATUS_INVALID_ARGUMENT,    /**< NULL pointer, uninitialized handle, or out-of-range value. */
    J1939DL_STATUS_QUEUE_FULL,          /**< TX/RX queue or TP session pool has no free slot. */
    J1939DL_STATUS_NOT_READY,           /**< Subsystem or resource is not currently ready. */
}J1939Dl_Status_t;

/** @brief Snapshot of queue overflow diagnostic counters. */
typedef struct {
    uint32_t txQueueFullCount;  /**< Number of dropped TX queue insertion attempts. */
    uint32_t rxQueueFullCount;  /**< Number of dropped RX queue insertion attempts. */
}J1939Dl_Diagnostics_t;

/**
 * @brief Callback invoked for received single-frame PDUs or reassembled TP messages.
 *
 * @param[in] pgn        Decoded 18-bit Parameter Group Number.
 * @param[in] sourceAddr 8-bit sender source address.
 * @param[in] destAddr   8-bit destination address (@ref J1939DL_GLOBAL_ADDRESS for broadcasts).
 * @param[in] data       Pointer to payload bytes.
 * @param[in] dataLength Payload length in bytes.
 * @param[in] userCtx    Opaque context pointer provided in @ref J1939Dl_Config_t.
 */
typedef void (*J1939Dl_RxCallback_t)(uint32_t pgn, uint8_t sourceAddr,
        uint8_t destAddr, const uint8_t* data, uint16_t dataLength, void* userCtx);

/** @brief Outcome reported to @ref J1939Dl_TxCallback_t. */
typedef enum {
    J1939DL_TX_OK = 0,          /**< Single frame accepted by driver, or TP transfer completed. */
    J1939DL_TX_ABORTED,         /**< RTS/CTS transfer aborted (local or remote Conn_Abort). */
    J1939DL_TX_TIMEOUT,         /**< TP transfer timed out (T3/T4 or BAM max gap). */
}J1939Dl_TxResult_t;

/**
 * @brief Callback invoked after a single-frame TX or multipacket TP TX finishes.
 *
 * @param[in] pgn      18-bit Parameter Group Number of the serviced frame/message.
 * @param[in] destAddr 8-bit destination address (@ref J1939DL_GLOBAL_ADDRESS for broadcasts).
 * @param[in] result   Completion outcome (@ref J1939Dl_TxResult_t).
 * @param[in] userCtx  Opaque context pointer provided in @ref J1939Dl_Config_t.
 */
typedef void (*J1939Dl_TxCallback_t)(uint32_t pgn, uint8_t destAddr,
        J1939Dl_TxResult_t result, void* userCtx);

/** @brief Single-frame CAN 2.0B / J1939-21 PDU representation. */
typedef struct {
    /** @brief PDU container holding the 29-bit header and up to 8 payload bytes. */
    struct {
        uint32_t header;        /**< 29-bit extended CAN ID (EDP and bits 29..31 must be 0). */
        uint8_t data[8];        /**< Single-frame payload bytes (up to 8). */
        uint16_t dataLength;    /**< Valid payload length in bytes (0..8). */
    }pdu;
}J1939Dl_t;

/** @} */

/**
 * @defgroup j1939dl_storage Static Storage Types
 * @brief Opaque caller-allocated storage structures (zero dynamic allocation).
 * @note Allocate instances statically and pass them via @ref J1939Dl_Config_t or
 *       @ref j1939DlInit. Do not access internal fields directly.
 * @{
 */

/** @brief Opaque Transport Protocol session state machine state. */
typedef enum {
    /** @cond INTERNAL */
    J1939DL_TP_IDLE = 0,
    J1939DL_TP_CONN_INIT,
    J1939DL_TP_DATA_TRANSFER,
    J1939DL_TP_HOLD_TRANSFER,
    J1939DL_TP_CONN_CLOSURE,
    J1939DL_TP_DATA_PROCESS,
    /** @endcond */
}J1939Dl_TpState_t;

/** @brief Opaque Transport Protocol session direction (RX or TX). */
typedef enum {
    /** @cond INTERNAL */
    J1939DL_TP_RX = 0,
    J1939DL_TP_TX = 1,
    /** @endcond */
}J1939Dl_TpConnectionType_t;

/** @brief Opaque monotonic software timer storage used by TP sessions. */
typedef struct {
    /** @cond INTERNAL */
    uint32_t startMs;
    uint32_t durationMs;
    bool active;
    bool elapsed;
    /** @endcond */
}J1939Dl_Timer_t;

/**
 * @brief Static storage for a single RTS/CTS Transport Protocol session.
 * @note Allocate an array statically and bind it with @ref J1939DL_RTS_POOL.
 *       Do not access internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    bool activeFlag;
    J1939Dl_TpConnectionType_t connectionType;
    J1939Dl_TpState_t connectionState;

    struct {
        uint8_t sourceAddress;
        uint8_t destinationAddress;
    }host;

    struct {
        uint8_t sourceAddress;
        uint8_t destinationAddress;
    }guest;

    uint16_t packetPointerIndex;
    uint16_t sentPackets;
    uint16_t rxNextPacket;
    uint16_t rxWindowEnd;
    uint8_t rxRetryCount;
    uint8_t pendingDtConfirms;
    bool ctsEstablished;
    bool rxWaitFirstPacket;
    bool rxNeedRetryCts;
    uint8_t receivedMask[32];

    struct {
        uint16_t totalMessageSize;
        uint8_t totalNumberOfPackets;
        uint8_t maximumNumberOfPackets;
        uint32_t packetedMessagePgn;
    }rts;

    struct {
        uint8_t numberOfPacketsToBeSent;
        uint8_t nextPacketNumber;
        uint32_t packetedMessagePgn;
    }cts;

    struct {
        J1939Dl_TpcmControlByte_t controlByte;
        J1939Dl_TpcmAbortReason_t abortReason;
        uint32_t packetedMessagePgn;
    }connAbort;

    struct {
        uint16_t totalMessageSize;
        uint8_t totalNumberOfPackets;
        uint32_t packetedMessagePgn;
    }endOfMsgAck;

    uint8_t data[J1939DL_TP_MAX_DATA_LENGTH];
    J1939Dl_Timer_t timer;
    bool txLastPacketSent;
    bool waitingTxConfirm;
    /** @endcond */
}J1939Dl_TpRtsSession_t;

/**
 * @brief Static storage for a single BAM Transport Protocol session.
 * @note Allocate an array statically and bind it with @ref J1939DL_BAM_POOL.
 *       Do not access internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    bool activeFlag;
    J1939Dl_TpConnectionType_t connectionType;
    J1939Dl_TpState_t connectionState;

    struct {
        uint8_t sourceAddress;
        uint8_t destinationAddress;
    }host;

    uint16_t packetPointerIndex;
    uint16_t receivedPacketCount;

    struct {
        uint16_t totalMessageSize;
        uint8_t totalNumberOfPackets;
        uint32_t packetedMessagePgn;
    }bam;

    uint8_t data[J1939DL_TP_MAX_DATA_LENGTH];
    J1939Dl_Timer_t minInterFrameInterval;
    J1939Dl_Timer_t maxInterFrameInterval;
    bool waitingTxConfirm;
    /** @endcond */
}J1939Dl_TpBamSession_t;

/** @} */

/**
 * @addtogroup j1939dl_types
 * @{
 */

/** @brief Descriptor binding a caller-owned array of RTS/CTS session slots. */
typedef struct {
    J1939Dl_TpRtsSession_t* sessions;   /**< Pointer to static session array (or @c NULL if disabled). */
    uint8_t count;                      /**< Number of session slots (must be @c 0 iff @c sessions is @c NULL). */
}J1939Dl_RtsPool_t;

/** @brief Descriptor binding a caller-owned array of BAM session slots. */
typedef struct {
    J1939Dl_TpBamSession_t* sessions;   /**< Pointer to static session array (or @c NULL if disabled). */
    uint8_t count;                      /**< Number of session slots (must be @c 0 iff @c sessions is @c NULL). */
}J1939Dl_BamPool_t;

/** @brief Instance initialization parameters passed to @ref j1939DlInit. */
typedef struct {
    uint8_t sourceAddress;                              /**< Local 8-bit node address (0..254; must not be @ref J1939DL_GLOBAL_ADDRESS). */
    uint8_t tpMaxRetries;                               /**< Max CTS retries (@c 0 uses @ref J1939DL_TP_MAX_RETRIES). */
    uint8_t tpDefaultCtsLimit;                          /**< Max packets per CTS (@c 0 uses @ref J1939DL_TP_DEFAULT_CTS_LIMIT; @c 1 is invalid). */
    J1939Dl_RtsPool_t rtsPool;                          /**< Optional RTS/CTS session pool (@c {0} disables RTS/CTS). */
    J1939Dl_BamPool_t bamPool;                          /**< Optional BAM session pool (@c {0} disables BAM). */
    void* userCtx;                                      /**< Opaque pointer forwarded to all registered callbacks. */
    J1939Dl_RxCallback_t rxCompleteCallback;            /**< Optional callback for received single-frame PDUs and reassembled TP messages. */
    J1939Dl_TxCallback_t txServicedCallback;            /**< Optional callback invoked once after a single-frame or TP message TX finishes. */
    bool useHwTxConfirm;                                /**< If @c true, defer TX completion and TP timing to @ref j1939DlEnqueueTxConfirm. */
}J1939Dl_Config_t;

/** @} */

/**
 * @addtogroup j1939dl_storage
 * @{
 */

/**
 * @brief Internal TX queue node stored in the fixed static node pool.
 * @note Do not access internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    uint32_t txHeader;
    uint8_t txData[8];
    uint8_t dlc;
    uint32_t ticket;
    uint8_t next;
    /** @endcond */
}J1939Dl_TxNode_t;

/**
 * @brief Internal FIFO head/tail pair for one 3-bit J1939 priority bin.
 * @note Do not access internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    uint8_t head;
    uint8_t tail;
    /** @endcond */
}J1939Dl_TxPrioList_t;

/**
 * @brief Internal O(1) static-pool 8-priority FIFO TX queue.
 * @note Do not access internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    J1939Dl_TxNode_t nodes[J1939DL_TX_QUEUE_SIZE];
    J1939Dl_TxPrioList_t prio[8];
    uint8_t priorityBinMask;
    uint8_t freeHead;
    uint8_t count;
    uint32_t nextTicket;
    bool txInProgress;
    /** @endcond */
}J1939Dl_TxQueue_t;

/**
 * @brief Internal hardware TX confirmation ring-buffer slot storage.
 * @note Do not access internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    uint32_t header;
    uint32_t timestampMs;
    bool success;
    /** @endcond */
}J1939Dl_TxConfirmEntry_t;

/**
 * @brief Internal RX ring-buffer slot storage.
 * @note Do not access internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    uint32_t header;
    uint8_t data[8];
    uint8_t dlc;
    /** @endcond */
}J1939Dl_RxQueueEntry_t;

/**
 * @brief Per-bus J1939-21 Data Link Layer instance handle.
 * @note Allocate statically and initialize with @ref j1939DlInit. Do not access
 *       internal fields directly.
 */
typedef struct {
    /** @cond INTERNAL */
    bool isInitialized;
    uint8_t sourceAddress;
    uint8_t tpMaxRetries;
    uint8_t tpDefaultCtsLimit;
    J1939Dl_RtsPool_t rtsPool;
    J1939Dl_BamPool_t bamPool;
    void* userCtx;
    J1939Dl_RxCallback_t rxCompleteCallback;
    J1939Dl_TxCallback_t txServicedCallback;
    bool useHwTxConfirm;

    J1939Dl_TxQueue_t txQueue;

    J1939Dl_TxConfirmEntry_t txConfirmEntries[J1939DL_TX_QUEUE_SIZE];
    uint8_t txConfirmHead;
    uint8_t txConfirmTail;
    uint8_t txConfirmCount;

    J1939Dl_RxQueueEntry_t rxEntries[J1939DL_RX_QUEUE_SIZE];
    uint8_t rxHead;
    uint8_t rxTail;
    uint8_t rxCount;

    uint32_t txQueueFullCount;
    uint32_t rxQueueFullCount;
    /** @endcond */
}J1939Dl_Handle_t;

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* J1939DL_TYPES_H */
