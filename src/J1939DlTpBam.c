/*
 * J1939DlTpBam.c
 *
 * Broadcast Announce Message (BAM) Transport Protocol state machines, frame
 * builders, and RX handlers operating on caller-supplied static session pools.
 */

#include "J1939DlInternal.h"
#include <string.h>

void j1939DlTpBamReset(J1939Dl_Handle_t* handle) {
    if (handle == NULL || handle->bamPool.sessions == NULL ||
            handle->bamPool.count == 0U) {
        return;
    }
    memset(handle->bamPool.sessions, 0,
            (size_t)handle->bamPool.count * sizeof(J1939Dl_TpBamSession_t));
}

/*----------------------------------------------------------------------------
 * BAM TP.CM and TP.DT Frame Builders
 *----------------------------------------------------------------------------*/

static J1939Dl_Status_t sendTpBamCmTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_TpBamSession_t* session) {
    J1939DL_ASSERT(handle != NULL);
    J1939DL_ASSERT(session != NULL);
    J1939Dl_t frame = {0};
    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(7U, 0U, 236U, J1939DL_GLOBAL_ADDRESS,
            session->host.sourceAddress);

    frame.pdu.data[0] = J1939DL_TPCM_BAM;
    frame.pdu.data[1] = (uint8_t)(session->bam.totalMessageSize & 0xFFU);
    frame.pdu.data[2] = (uint8_t)((session->bam.totalMessageSize >> 8) & 0xFFU);
    frame.pdu.data[3] = session->bam.totalNumberOfPackets;
    frame.pdu.data[4] = 0xFFU;
    frame.pdu.data[5] = (uint8_t)(session->bam.packetedMessagePgn & 0xFFU);
    frame.pdu.data[6] = (uint8_t)((session->bam.packetedMessagePgn >> 8) & 0xFFU);
    frame.pdu.data[7] = (uint8_t)((session->bam.packetedMessagePgn >> 16) & 0xFFU);

    return j1939DlEnqueueTxFrame(handle, &frame);
}

static J1939Dl_TpResult_t sendTpBamDtTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_TpBamSession_t* session, uint16_t sequenceNumber) {
    J1939DL_ASSERT(handle != NULL);
    J1939DL_ASSERT(session != NULL);
    if (sequenceNumber == 0U || sequenceNumber > J1939DL_TP_MAX_PACKETS ||
            sequenceNumber > session->bam.totalNumberOfPackets) {
        return J1939DL_TP_PACKET_LIMIT;
    }
    if (session->connectionType != J1939DL_TP_TX ||
            session->connectionState != J1939DL_TP_DATA_TRANSFER) {
        return J1939DL_TP_INVALID_STATE;
    }

    const uint16_t packetIndex = (uint16_t)(sequenceNumber - 1U);
    J1939Dl_t frame = {0};
    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(7U, 0U, 235U, J1939DL_GLOBAL_ADDRESS,
            session->host.sourceAddress);

    frame.pdu.data[0] = (uint8_t)sequenceNumber;
    for (uint8_t i = 0U; i < J1939DL_TP_PACKED_DATA_SIZE; i++) {
        const uint16_t offset =
                (uint16_t)(packetIndex * J1939DL_TP_PACKED_DATA_SIZE) + i;
        frame.pdu.data[i + 1U] = offset < session->bam.totalMessageSize ?
                session->data[offset] : 0xFFU;
    }

    J1939Dl_Status_t status = j1939DlEnqueueTxFrame(handle, &frame);
    return status == J1939DL_STATUS_OK ? J1939DL_TP_OK :
            (status == J1939DL_STATUS_QUEUE_FULL ? J1939DL_TP_QUEUE_FULL :
            J1939DL_TP_INVALID_STATE);
}

/*----------------------------------------------------------------------------
 * Session Lookup & Allocation Helpers
 *----------------------------------------------------------------------------*/

static J1939Dl_TpBamSession_t* findBamRxSession(J1939Dl_Handle_t* handle,
        uint8_t source) {
    for (uint8_t i = 0U; i < handle->bamPool.count; i++) {
        J1939Dl_TpBamSession_t* session = &handle->bamPool.sessions[i];
        if (session->activeFlag &&
                session->connectionType == J1939DL_TP_RX &&
                session->host.sourceAddress == source) {
            return session;
        }
    }
    return NULL;
}

static J1939Dl_TpBamSession_t* allocateBamSession(J1939Dl_Handle_t* handle) {
    for (uint8_t i = 0U; i < handle->bamPool.count; i++) {
        J1939Dl_TpBamSession_t* session = &handle->bamPool.sessions[i];
        if (!session->activeFlag) {
            memset(session, 0, sizeof(*session));
            session->activeFlag = true;
            return session;
        }
    }
    return NULL;
}

/*----------------------------------------------------------------------------
 * Internal BAM Entry Points
 *----------------------------------------------------------------------------*/

J1939Dl_Status_t j1939DlEnqueueTpBamMsg(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t source, const uint8_t* data, uint16_t dataLength) {
    if (handle->bamPool.sessions == NULL || handle->bamPool.count == 0U) {
        return J1939DL_STATUS_NOT_READY;
    }

    for (uint8_t i = 0U; i < handle->bamPool.count; i++) {
        const J1939Dl_TpBamSession_t* active = &handle->bamPool.sessions[i];
        if (active->activeFlag && active->connectionType == J1939DL_TP_TX) {
            return J1939DL_STATUS_NOT_READY;
        }
    }

    J1939Dl_TpBamSession_t* session = allocateBamSession(handle);
    if (session == NULL) {
        return J1939DL_STATUS_NOT_READY;
    }

    const uint8_t packetCount = (uint8_t)((dataLength +
            J1939DL_TP_PACKED_DATA_SIZE - 1U) / J1939DL_TP_PACKED_DATA_SIZE);

    session->connectionType = J1939DL_TP_TX;
    session->connectionState = J1939DL_TP_CONN_INIT;
    session->host.sourceAddress = source;
    session->host.destinationAddress = J1939DL_GLOBAL_ADDRESS;
    session->bam.totalMessageSize = dataLength;
    session->bam.totalNumberOfPackets = packetCount;
    session->bam.packetedMessagePgn = pgn;
    memcpy(session->data, data, dataLength);
    session->packetPointerIndex = 1U;
    setTimer(&session->maxInterFrameInterval,
            J1939DL_TP_BAM_MAX_GAP_MS + 1U);
    return J1939DL_STATUS_OK;
}

void j1939DlTpBamCmRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        const uint8_t rxData[8]) {
    if (handle == NULL || rxData == NULL || rxData[0] != J1939DL_TPCM_BAM ||
            dest != J1939DL_GLOBAL_ADDRESS || handle->bamPool.sessions == NULL ||
            handle->bamPool.count == 0U) {
        return;
    }

    const uint16_t messageSize =
            (uint16_t)(((uint16_t)rxData[2] << 8) | rxData[1]);
    const uint8_t packetCount = rxData[3];
    const uint32_t pgn = ((uint32_t)rxData[7] << 16) |
            ((uint32_t)rxData[6] << 8) | rxData[5];
    if (!j1939DlIsValidPgn(pgn) ||
            messageSize < 9U || messageSize > J1939DL_TP_MAX_DATA_LENGTH ||
            packetCount < 2U) {
        return;
    }
    const uint8_t expected = (uint8_t)((messageSize +
            J1939DL_TP_PACKED_DATA_SIZE - 1U) / J1939DL_TP_PACKED_DATA_SIZE);
    if (packetCount != expected) {
        return;
    }

    J1939Dl_TpBamSession_t* session = findBamRxSession(handle, source);
    if (session == NULL) {
        session = allocateBamSession(handle);
    }
    if (session == NULL) {
        return;
    }

    memset(session, 0, sizeof(*session));
    session->activeFlag = true;
    session->connectionType = J1939DL_TP_RX;
    session->connectionState = J1939DL_TP_DATA_TRANSFER;
    session->host.sourceAddress = source;
    session->host.destinationAddress = J1939DL_GLOBAL_ADDRESS;
    session->bam.totalMessageSize = messageSize;
    session->bam.totalNumberOfPackets = packetCount;
    session->bam.packetedMessagePgn = pgn;
    session->packetPointerIndex = 1U;
    session->receivedPacketCount = 0U;
    setTimer(&session->minInterFrameInterval, J1939DL_TP_T1_TOUT);
}

void j1939DlTpBamDtRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        uint8_t sequence, const uint8_t data[7]) {
    if (handle == NULL || data == NULL || dest != J1939DL_GLOBAL_ADDRESS ||
            handle->bamPool.sessions == NULL) {
        return;
    }
    J1939Dl_TpBamSession_t* session = findBamRxSession(handle, source);
    if (session == NULL ||
            session->connectionState != J1939DL_TP_DATA_TRANSFER) {
        return;
    }
    if (sequence == 0U ||
            sequence != session->packetPointerIndex ||
            sequence > session->bam.totalNumberOfPackets) {
        memset(session, 0, sizeof(*session));
        return;
    }

    const uint16_t packetIndex = (uint16_t)(sequence - 1U);
    memcpy(&session->data[packetIndex * J1939DL_TP_PACKED_DATA_SIZE], data,
            J1939DL_TP_PACKED_DATA_SIZE);
    session->packetPointerIndex++;
    session->receivedPacketCount++;
    if (session->receivedPacketCount >= session->bam.totalNumberOfPackets) {
        const uint32_t rxPgn = session->bam.packetedMessagePgn;
        const uint8_t rxSource = session->host.sourceAddress;
        const uint8_t rxDest = session->host.destinationAddress;
        const uint16_t rxSize = session->bam.totalMessageSize;
        clearTimer(&session->minInterFrameInterval);
        j1939DlNotifyRxTpMsgComplete(handle, rxPgn, rxSource, rxDest,
                session->data, rxSize);
        memset(session, 0, sizeof(*session));
    } else {
        resetTimer(&session->minInterFrameInterval);
    }
}

void j1939DlTpBamProcess(J1939Dl_Handle_t* handle) {
    if (handle == NULL || handle->bamPool.sessions == NULL) {
        return;
    }

    for (uint8_t i = 0U; i < handle->bamPool.count; i++) {
        J1939Dl_TpBamSession_t* session = &handle->bamPool.sessions[i];
        if (!session->activeFlag) {
            continue;
        }

        if (session->connectionType == J1939DL_TP_TX) {
            switch (session->connectionState) {
                case J1939DL_TP_CONN_INIT:
                    if (sendTpBamCmTxFrame(handle, session) == J1939DL_STATUS_OK) {
                        session->connectionState = J1939DL_TP_DATA_TRANSFER;
                        session->packetPointerIndex = 1U;
                        if (handle->useHwTxConfirm) {
                            session->waitingTxConfirm = true;
                            clearTimer(&session->minInterFrameInterval);
                            setTimer(&session->maxInterFrameInterval,
                                    J1939DL_TP_BAM_MAX_GAP_MS + 1U);
                        } else {
                            setTimer(&session->minInterFrameInterval,
                                    J1939DL_TP_BAM_MIN_GAP_MS);
                            setTimer(&session->maxInterFrameInterval,
                                    J1939DL_TP_BAM_MAX_GAP_MS + 1U);
                        }
                    } else if (hasTimerElapsed(&session->maxInterFrameInterval)) {
                        const uint32_t txPgn = session->bam.packetedMessagePgn;
                        memset(session, 0, sizeof(*session));
                        j1939DlNotifyTxTpMsgResult(handle, txPgn,
                                J1939DL_GLOBAL_ADDRESS, J1939DL_TX_TIMEOUT);
                    }
                    break;

                case J1939DL_TP_DATA_TRANSFER:
                    if (hasTimerElapsed(&session->maxInterFrameInterval)) {
                        const uint32_t txPgn = session->bam.packetedMessagePgn;
                        memset(session, 0, sizeof(*session));
                        j1939DlNotifyTxTpMsgResult(handle, txPgn,
                                J1939DL_GLOBAL_ADDRESS, J1939DL_TX_TIMEOUT);
                    } else if (!session->waitingTxConfirm &&
                            hasTimerElapsed(&session->minInterFrameInterval)) {
                        J1939Dl_TpResult_t result = sendTpBamDtTxFrame(handle,
                                session, session->packetPointerIndex);
                        if (result == J1939DL_TP_OK) {
                            session->packetPointerIndex++;
                            if (handle->useHwTxConfirm) {
                                session->waitingTxConfirm = true;
                                clearTimer(&session->minInterFrameInterval);
                            } else if (session->packetPointerIndex >
                                    session->bam.totalNumberOfPackets) {
                                const uint32_t txPgn =
                                        session->bam.packetedMessagePgn;
                                memset(session, 0, sizeof(*session));
                                j1939DlNotifyTxTpMsgResult(handle, txPgn,
                                        J1939DL_GLOBAL_ADDRESS,
                                        J1939DL_TX_OK);
                            } else {
                                resetTimer(&session->minInterFrameInterval);
                                resetTimer(&session->maxInterFrameInterval);
                            }
                        }
                    }
                    break;

                default:
                    break;
            }
        } else if (session->connectionType == J1939DL_TP_RX) {
            if (session->connectionState == J1939DL_TP_DATA_TRANSFER &&
                    hasTimerElapsed(&session->minInterFrameInterval)) {
                memset(session, 0, sizeof(*session));
            }
        }
    }
}

void j1939DlTpBamOnTxConfirm(J1939Dl_Handle_t* handle, uint32_t pgn,
        bool success, uint32_t txTimestampMs) {
    if (handle == NULL || handle->bamPool.sessions == NULL) {
        return;
    }

    for (uint8_t i = 0U; i < handle->bamPool.count; i++) {
        J1939Dl_TpBamSession_t* session = &handle->bamPool.sessions[i];
        if (!session->activeFlag ||
                session->connectionType != J1939DL_TP_TX ||
                !session->waitingTxConfirm) {
            continue;
        }
        const uint32_t txPgn = session->bam.packetedMessagePgn;
        if (!success) {
            memset(session, 0, sizeof(*session));
            j1939DlNotifyTxTpMsgResult(handle, txPgn, J1939DL_GLOBAL_ADDRESS,
                    J1939DL_TX_ABORTED);
            return;
        }
        session->waitingTxConfirm = false;
        if (pgn == J1939DL_PGN_TP_DT &&
                session->packetPointerIndex > session->bam.totalNumberOfPackets) {
            memset(session, 0, sizeof(*session));
            j1939DlNotifyTxTpMsgResult(handle, txPgn, J1939DL_GLOBAL_ADDRESS,
                    J1939DL_TX_OK);
            return;
        }
        setTimerAt(&session->minInterFrameInterval, txTimestampMs,
                J1939DL_TP_BAM_MIN_GAP_MS);
        setTimerAt(&session->maxInterFrameInterval, txTimestampMs,
                J1939DL_TP_BAM_MAX_GAP_MS + 1U);
        return;
    }
}
