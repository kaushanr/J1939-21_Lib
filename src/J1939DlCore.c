/*
 * J1939DlCore.c
 *
 * Per-instance initialization, reset, address accessors, callback dispatch,
 * cooperative scheduler wrappers, and Transport Protocol TX entry points.
 * Zero mutable global state: all state lives inside J1939Dl_Handle_t.
 */

#include "J1939DlInternal.h"
#include <string.h>

J1939DL_WEAK_DECL(j1939AssertionFailed)
void j1939AssertionFailed(const char* file, uint32_t line) {
    (void)file;
    (void)line;
    while (1) {
        J1939DL_NOP();
    }
}

J1939DL_WEAK_DECL(j1939PlatformLock)
void j1939PlatformLock(const J1939Dl_Handle_t* handle) {
    (void)handle;
}

J1939DL_WEAK_DECL(j1939PlatformUnlock)
void j1939PlatformUnlock(const J1939Dl_Handle_t* handle) {
    (void)handle;
}

uint32_t j1939DlGetVersion(void) {
    return (uint32_t)J1939DL_VERSION;
}

const char* j1939DlGetVersionString(void) {
    return J1939DL_VERSION_STR;
}

J1939Dl_Status_t j1939DlInit(J1939Dl_Handle_t* handle,
        const J1939Dl_Config_t* config) {
    if (handle == NULL || config == NULL) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    if (config->sourceAddress == J1939DL_GLOBAL_ADDRESS ||
            config->tpDefaultCtsLimit == 1U) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    if ((config->rtsPool.sessions == NULL) != (config->rtsPool.count == 0U) ||
            (config->bamPool.sessions == NULL) != (config->bamPool.count == 0U)) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }

    uint32_t criticalState = j1939DlEnterCritical();
    memset(handle, 0, sizeof(*handle));
    handle->sourceAddress = config->sourceAddress;
    handle->tpMaxRetries = (config->tpMaxRetries == 0U) ?
            (uint8_t)J1939DL_TP_MAX_RETRIES : config->tpMaxRetries;
    handle->tpDefaultCtsLimit = (config->tpDefaultCtsLimit == 0U) ?
            (uint8_t)J1939DL_TP_DEFAULT_CTS_LIMIT : config->tpDefaultCtsLimit;
    handle->rtsPool = config->rtsPool;
    handle->bamPool = config->bamPool;
    handle->userCtx = config->userCtx;
    handle->rxCompleteCallback = config->rxCompleteCallback;
    handle->txServicedCallback = config->txServicedCallback;
    handle->useHwTxConfirm = config->useHwTxConfirm;
    j1939DlQueueReset(handle);
    j1939DlTpRtsReset(handle);
    j1939DlTpBamReset(handle);
    handle->isInitialized = true;
    j1939DlExitCritical(criticalState);

    return J1939DL_STATUS_OK;
}

void j1939DlReset(J1939Dl_Handle_t* handle) {
    if (handle == NULL || !handle->isInitialized) {
        return;
    }
    j1939PlatformLock(handle);
    j1939DlQueueReset(handle);
    j1939DlTpRtsReset(handle);
    j1939DlTpBamReset(handle);
    j1939PlatformUnlock(handle);
}

J1939Dl_Status_t j1939DlSetSourceAddress(J1939Dl_Handle_t* handle,
        uint8_t address) {
    if (handle == NULL || !handle->isInitialized ||
            address == J1939DL_GLOBAL_ADDRESS) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    uint32_t criticalState = j1939DlEnterCritical();
    handle->sourceAddress = address;
    j1939DlExitCritical(criticalState);
    return J1939DL_STATUS_OK;
}

uint8_t j1939DlGetSourceAddress(const J1939Dl_Handle_t* handle) {
    if (handle == NULL || !handle->isInitialized) {
        return J1939DL_GLOBAL_ADDRESS;
    }
    uint32_t criticalState = j1939DlEnterCritical();
    uint8_t address = handle->sourceAddress;
    j1939DlExitCritical(criticalState);
    return address;
}

void j1939DlNotifyRxFrameComplete(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t sourceAddr, uint8_t destAddr, const uint8_t* data,
        uint16_t dataLength) {
    if (handle != NULL && handle->rxCompleteCallback != NULL) {
        handle->rxCompleteCallback(pgn, sourceAddr, destAddr, data, dataLength,
                handle->userCtx);
    }
}

void j1939DlNotifyRxTpMsgComplete(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t sourceAddr, uint8_t destAddr, const uint8_t* data,
        uint16_t dataLength) {
    if (handle != NULL && handle->rxCompleteCallback != NULL) {
        handle->rxCompleteCallback(pgn, sourceAddr, destAddr, data, dataLength,
                handle->userCtx);
    }
}

void j1939DlNotifyTxFrameResult(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t destAddr, J1939Dl_TxResult_t result) {
    if (handle != NULL && handle->txServicedCallback != NULL) {
        handle->txServicedCallback(pgn, destAddr, result, handle->userCtx);
    }
}

void j1939DlNotifyTxTpMsgResult(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t destAddr, J1939Dl_TxResult_t result) {
    if (handle != NULL && handle->txServicedCallback != NULL) {
        handle->txServicedCallback(pgn, destAddr, result, handle->userCtx);
    }
}

static J1939Dl_Status_t j1939DlEnqueueTpTxMsg(J1939Dl_Handle_t* handle,
        uint32_t pgn, uint8_t destAddr, const uint8_t* data,
        uint16_t dataLength) {
    J1939DL_ASSERT(handle != NULL && handle->isInitialized);
    J1939DL_ASSERT(data != NULL && dataLength >= 9U &&
            dataLength <= J1939DL_TP_MAX_DATA_LENGTH);
    J1939DL_ASSERT(j1939DlIsValidPgn(pgn));
    const uint8_t source = j1939DlGetSourceAddress(handle);
    j1939PlatformLock(handle);
    J1939Dl_Status_t status;
    if (destAddr == J1939DL_GLOBAL_ADDRESS) {
        status = j1939DlEnqueueTpBamMsg(handle, pgn, source, data, dataLength);
    } else {
        status = j1939DlEnqueueTpRtsMsg(handle, pgn, source, destAddr, data,
                dataLength);
    }
    j1939PlatformUnlock(handle);
    return status;
}

J1939Dl_Status_t j1939DlEnqueueTxMsg(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t destAddr, uint8_t priority, const uint8_t* data,
        uint16_t dataLength) {
    if (handle == NULL || !handle->isInitialized) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    if (priority > 7U || !j1939DlIsValidPgn(pgn) ||
            dataLength > J1939DL_TP_MAX_DATA_LENGTH ||
            (data == NULL && dataLength > 0U)) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }

    if (dataLength <= 8U) {
        const uint8_t dp = (uint8_t)((pgn >> 16) & 0x01U);
        const uint8_t pf = (uint8_t)((pgn >> 8) & 0xFFU);
        const uint8_t pgnPs = (uint8_t)(pgn & 0xFFU);
        uint8_t ps;

        if (pf < J1939DL_PDU2_BOUNDARY_MIN) {
            ps = destAddr;
        } else {
            if (destAddr != J1939DL_GLOBAL_ADDRESS) {
                return J1939DL_STATUS_INVALID_ARGUMENT;
            }
            ps = pgnPs;
        }

        J1939Dl_t frame = {0};
        frame.pdu.header = J1939DL_HDR_SET(priority, dp, pf, ps,
                j1939DlGetSourceAddress(handle));
        frame.pdu.dataLength = dataLength;
        if (dataLength > 0U) {
            memcpy(frame.pdu.data, data, dataLength);
        }
        return j1939DlEnqueueTxFrame(handle, &frame);
    }

    return j1939DlEnqueueTpTxMsg(handle, pgn, destAddr, data, dataLength);
}

void j1939DlProcessTp(J1939Dl_Handle_t* handle) {
    if (handle == NULL || !handle->isInitialized) {
        return;
    }
    j1939DlQueueProcessTxConfirm(handle);
    j1939PlatformLock(handle);
    j1939DlTpRtsProcess(handle);
    j1939DlTpBamProcess(handle);
    j1939PlatformUnlock(handle);
}

void j1939DlProcess(J1939Dl_Handle_t* handle, uint8_t maxRxFrames,
        uint8_t maxTxFrames) {
    if (handle == NULL || !handle->isInitialized) {
        return;
    }
    (void)j1939DlProcessRx(handle, maxRxFrames);
    j1939DlProcessTp(handle);
    (void)j1939DlProcessTx(handle, maxTxFrames);
}
