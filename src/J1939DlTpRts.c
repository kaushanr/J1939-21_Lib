/*
 * J1939DlTpRts.c
 *
 * Connection-mode (RTS/CTS) Transport Protocol state machines, frame
 * builders, and RX handlers operating on caller-supplied static session pools.
 */

#include "J1939DlInternal.h"
#include <string.h>

void j1939DlTpRtsReset(J1939Dl_Handle_t* handle) {
    if (handle == NULL || handle->rtsPool.sessions == NULL ||
            handle->rtsPool.count == 0U) {
        return;
    }
    memset(handle->rtsPool.sessions, 0,
            (size_t)handle->rtsPool.count * sizeof(J1939Dl_TpRtsSession_t));
}

/*----------------------------------------------------------------------------
 * RTS/CTS TP.CM and TP.DT Frame Builders
 *----------------------------------------------------------------------------*/

static J1939Dl_Status_t sendTpRtsCmTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_TpRtsSession_t* session) {
    J1939DL_ASSERT(handle != NULL);
    J1939DL_ASSERT(session != NULL);
    J1939Dl_t frame = {0};
    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(7U, 0U, 236U,
            session->host.destinationAddress, session->host.sourceAddress);

    frame.pdu.data[0] = J1939DL_TPCM_RTS;
    frame.pdu.data[1] = (uint8_t)(session->rts.totalMessageSize & 0xFFU);
    frame.pdu.data[2] = (uint8_t)((session->rts.totalMessageSize >> 8) & 0xFFU);
    frame.pdu.data[3] = session->rts.totalNumberOfPackets;
    frame.pdu.data[4] = session->rts.maximumNumberOfPackets;
    frame.pdu.data[5] = (uint8_t)(session->rts.packetedMessagePgn & 0xFFU);
    frame.pdu.data[6] = (uint8_t)((session->rts.packetedMessagePgn >> 8) & 0xFFU);
    frame.pdu.data[7] = (uint8_t)((session->rts.packetedMessagePgn >> 16) & 0xFFU);

    return j1939DlEnqueueTxFrame(handle, &frame);
}

static J1939Dl_Status_t sendTpCtsCmTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_TpRtsSession_t* session) {
    J1939DL_ASSERT(handle != NULL);
    J1939DL_ASSERT(session != NULL);
    J1939Dl_t frame = {0};
    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(7U, 0U, 236U,
            session->guest.destinationAddress, session->guest.sourceAddress);

    frame.pdu.data[0] = J1939DL_TPCM_CTS;
    frame.pdu.data[1] = session->cts.numberOfPacketsToBeSent;
    frame.pdu.data[2] = session->cts.nextPacketNumber;
    frame.pdu.data[3] = 0xFFU;
    frame.pdu.data[4] = 0xFFU;
    frame.pdu.data[5] = (uint8_t)(session->cts.packetedMessagePgn & 0xFFU);
    frame.pdu.data[6] = (uint8_t)((session->cts.packetedMessagePgn >> 8) & 0xFFU);
    frame.pdu.data[7] = (uint8_t)((session->cts.packetedMessagePgn >> 16) & 0xFFU);

    return j1939DlEnqueueTxFrame(handle, &frame);
}

static J1939Dl_Status_t sendTpEndOfMsgAckCmTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_TpRtsSession_t* session) {
    J1939DL_ASSERT(handle != NULL);
    J1939DL_ASSERT(session != NULL);
    J1939Dl_t frame = {0};
    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(7U, 0U, 236U,
            session->guest.destinationAddress, session->guest.sourceAddress);

    frame.pdu.data[0] = J1939DL_TPCM_EOM_ACK;
    frame.pdu.data[1] = (uint8_t)(session->endOfMsgAck.totalMessageSize & 0xFFU);
    frame.pdu.data[2] =
            (uint8_t)((session->endOfMsgAck.totalMessageSize >> 8) & 0xFFU);
    frame.pdu.data[3] = session->endOfMsgAck.totalNumberOfPackets;
    frame.pdu.data[4] = 0xFFU;
    frame.pdu.data[5] =
            (uint8_t)(session->endOfMsgAck.packetedMessagePgn & 0xFFU);
    frame.pdu.data[6] =
            (uint8_t)((session->endOfMsgAck.packetedMessagePgn >> 8) & 0xFFU);
    frame.pdu.data[7] =
            (uint8_t)((session->endOfMsgAck.packetedMessagePgn >> 16) & 0xFFU);

    return j1939DlEnqueueTxFrame(handle, &frame);
}

static J1939Dl_Status_t sendTpConnAbortFrame(J1939Dl_Handle_t* handle,
        uint8_t sourceAddr, uint8_t destAddr,
        J1939Dl_TpcmAbortReason_t reason, uint32_t pgn) {
    J1939DL_ASSERT(handle != NULL);
    J1939Dl_t frame = {0};
    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(7U, 0U, 236U, destAddr, sourceAddr);

    frame.pdu.data[0] = J1939DL_TPCM_ABORT;
    frame.pdu.data[1] = (uint8_t)reason;
    frame.pdu.data[2] = 0xFFU;
    frame.pdu.data[3] = 0xFFU;
    frame.pdu.data[4] = 0xFFU;
    frame.pdu.data[5] = (uint8_t)(pgn & 0xFFU);
    frame.pdu.data[6] = (uint8_t)((pgn >> 8) & 0xFFU);
    frame.pdu.data[7] = (uint8_t)((pgn >> 16) & 0xFFU);

    return j1939DlEnqueueTxFrame(handle, &frame);
}

static J1939Dl_Status_t sendTpConnAbortCmTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_TpRtsSession_t* session) {
    J1939DL_ASSERT(handle != NULL);
    J1939DL_ASSERT(session != NULL);

    if (session->connectionType == J1939DL_TP_TX) {
        return sendTpConnAbortFrame(handle, session->host.sourceAddress,
                session->host.destinationAddress, session->connAbort.abortReason,
                session->connAbort.packetedMessagePgn);
    }
    if (session->connectionType == J1939DL_TP_RX) {
        return sendTpConnAbortFrame(handle, session->guest.sourceAddress,
                session->guest.destinationAddress, session->connAbort.abortReason,
                session->connAbort.packetedMessagePgn);
    }
    return J1939DL_STATUS_INVALID_ARGUMENT;
}

static J1939Dl_TpResult_t sendTpRtsDtTxFrame(J1939Dl_Handle_t* handle,
        const J1939Dl_TpRtsSession_t* session, uint16_t index) {
    J1939DL_ASSERT(handle != NULL);
    J1939DL_ASSERT(session != NULL);
    if (index == 0U || index > J1939DL_TP_MAX_PACKETS ||
            index > session->rts.totalNumberOfPackets) {
        return J1939DL_TP_PACKET_LIMIT;
    }
    if (session->connectionType != J1939DL_TP_TX ||
            session->connectionState != J1939DL_TP_DATA_TRANSFER) {
        return J1939DL_TP_INVALID_STATE;
    }

    const uint16_t packetIndex = (uint16_t)(index - 1U);
    J1939DL_ASSERT(packetIndex < J1939DL_TP_MAX_PACKETS);
    J1939Dl_t frame = {0};
    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(7U, 0U, 235U,
            session->host.destinationAddress, session->host.sourceAddress);

    frame.pdu.data[0] = (uint8_t)index;
    for (uint8_t i = 0U; i < J1939DL_TP_PACKED_DATA_SIZE; i++) {
        const uint16_t offset =
                (uint16_t)(packetIndex * J1939DL_TP_PACKED_DATA_SIZE) + i;
        frame.pdu.data[i + 1U] = offset < session->rts.totalMessageSize ?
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

static J1939Dl_TpRtsSession_t* findRtsRxSession(J1939Dl_Handle_t* handle,
        uint8_t source, uint8_t dest, uint32_t pgn) {
    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (session->activeFlag &&
                session->connectionType == J1939DL_TP_RX &&
                session->host.sourceAddress == source &&
                session->host.destinationAddress == dest &&
                session->rts.packetedMessagePgn == pgn) {
            return session;
        }
    }
    return NULL;
}

static J1939Dl_TpRtsSession_t* findRtsTxSession(J1939Dl_Handle_t* handle,
        uint8_t responder, uint8_t originator, uint32_t pgn) {
    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (session->activeFlag &&
                session->connectionType == J1939DL_TP_TX &&
                session->host.sourceAddress == originator &&
                session->host.destinationAddress == responder &&
                session->rts.packetedMessagePgn == pgn) {
            return session;
        }
    }
    return NULL;
}

static J1939Dl_TpRtsSession_t* findRtsByPeer(J1939Dl_Handle_t* handle,
        uint8_t source, uint8_t dest) {
    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (session->activeFlag &&
                session->connectionType == J1939DL_TP_RX &&
                session->host.sourceAddress == source &&
                session->host.destinationAddress == dest) {
            return session;
        }
    }
    return NULL;
}

static J1939Dl_TpRtsSession_t* allocateRtsSession(J1939Dl_Handle_t* handle) {
    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (!session->activeFlag) {
            memset(session, 0, sizeof(*session));
            session->activeFlag = true;
            return session;
        }
    }
    return NULL;
}

static void triggerRtsAbort(J1939Dl_Handle_t* handle,
        J1939Dl_TpRtsSession_t* session, J1939Dl_TpcmAbortReason_t reason) {
    session->connAbort.controlByte = J1939DL_TPCM_ABORT;
    session->connAbort.abortReason = reason;
    session->connAbort.packetedMessagePgn = session->rts.packetedMessagePgn;
    if (sendTpConnAbortCmTxFrame(handle, session) == J1939DL_STATUS_OK) {
        session->connAbort.controlByte = J1939DL_TPCM_NONE;
        clearTimer(&session->timer);
    } else {
        setTimer(&session->timer, J1939DL_TP_TR_TOUT);
    }
    session->connectionState = J1939DL_TP_CONN_CLOSURE;
}

/*----------------------------------------------------------------------------
 * Internal RTS Entry Points
 *----------------------------------------------------------------------------*/

J1939Dl_Status_t j1939DlEnqueueTpRtsMsg(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t source, uint8_t destAddr, const uint8_t* data,
        uint16_t dataLength) {
    if (handle->rtsPool.sessions == NULL || handle->rtsPool.count == 0U) {
        return J1939DL_STATUS_NOT_READY;
    }

    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        const J1939Dl_TpRtsSession_t* active = &handle->rtsPool.sessions[i];
        if (active->activeFlag && active->connectionType == J1939DL_TP_TX &&
                active->host.sourceAddress == source &&
                active->host.destinationAddress == destAddr) {
            return J1939DL_STATUS_NOT_READY;
        }
    }

    J1939Dl_TpRtsSession_t* session = allocateRtsSession(handle);
    if (session == NULL) {
        return J1939DL_STATUS_NOT_READY;
    }

    const uint8_t packetCount = (uint8_t)((dataLength +
            J1939DL_TP_PACKED_DATA_SIZE - 1U) / J1939DL_TP_PACKED_DATA_SIZE);

    session->connectionType = J1939DL_TP_TX;
    session->connectionState = J1939DL_TP_CONN_INIT;
    session->host.sourceAddress = source;
    session->host.destinationAddress = destAddr;
    session->guest.sourceAddress = destAddr;
    session->guest.destinationAddress = source;
    session->rts.totalMessageSize = dataLength;
    session->rts.totalNumberOfPackets = packetCount;
    session->rts.maximumNumberOfPackets = handle->tpDefaultCtsLimit;
    session->rts.packetedMessagePgn = pgn;
    memcpy(session->data, data, dataLength);
    session->packetPointerIndex = 1U;
    session->rxNextPacket = 1U;
    setTimer(&session->timer, J1939DL_TP_T3_TOUT);
    return J1939DL_STATUS_OK;
}

static void handleRtsRxFrame(J1939Dl_Handle_t* handle, uint8_t source,
        uint8_t dest, const uint8_t rxData[8]) {
    const uint8_t localAddr = j1939DlGetSourceAddress(handle);
    if (dest != localAddr) {
        return;
    }

    const uint16_t messageSize =
            (uint16_t)(((uint16_t)rxData[2] << 8) | rxData[1]);
    const uint8_t packetCount = rxData[3];
    const uint8_t maximum = rxData[4];
    const uint32_t pgn = ((uint32_t)rxData[7] << 16) |
            ((uint32_t)rxData[6] << 8) | rxData[5];
    if (handle->rtsPool.sessions == NULL || handle->rtsPool.count == 0U ||
            !j1939DlIsValidPgn(pgn) ||
            messageSize < 9U || messageSize > J1939DL_TP_MAX_DATA_LENGTH ||
            packetCount < 2U || maximum < 2U) {
        (void)sendTpConnAbortFrame(handle, localAddr, source,
                J1939DL_ABORT_RESOURCES, pgn);
        return;
    }
    const uint8_t expectedPackets = (uint8_t)((messageSize +
            J1939DL_TP_PACKED_DATA_SIZE - 1U) / J1939DL_TP_PACKED_DATA_SIZE);
    if (packetCount != expectedPackets) {
        (void)sendTpConnAbortFrame(handle, localAddr, source,
                J1939DL_ABORT_RESOURCES, pgn);
        return;
    }

    J1939Dl_TpRtsSession_t* session = findRtsRxSession(handle, source, dest, pgn);
    if (session == NULL) {
        if (findRtsByPeer(handle, source, dest) != NULL) {
            (void)sendTpConnAbortFrame(handle, localAddr, source,
                    J1939DL_ABORT_OPEN_SESSION, pgn);
            return;
        }
        session = allocateRtsSession(handle);
    }
    if (session == NULL) {
        (void)sendTpConnAbortFrame(handle, localAddr, source,
                J1939DL_ABORT_OPEN_SESSION, pgn);
        return;
    }

    memset(session, 0, sizeof(*session));
    session->activeFlag = true;
    session->connectionType = J1939DL_TP_RX;
    session->connectionState = J1939DL_TP_CONN_INIT;
    session->host.sourceAddress = source;
    session->host.destinationAddress = dest;
    session->guest.sourceAddress = localAddr;
    session->guest.destinationAddress = source;
    session->rts.totalMessageSize = messageSize;
    session->rts.totalNumberOfPackets = packetCount;
    session->rts.maximumNumberOfPackets = maximum;
    session->rts.packetedMessagePgn = pgn;
    session->packetPointerIndex = 1U;
    session->rxNextPacket = 1U;
    session->rxWindowEnd = 0U;
    setTimer(&session->timer, J1939DL_TP_T2_TOUT);
}

static void handleCtsRxFrame(J1939Dl_Handle_t* handle, uint8_t source,
        uint8_t dest, const uint8_t rxData[8]) {
    if (dest != j1939DlGetSourceAddress(handle)) {
        return;
    }

    const uint8_t count = rxData[1];
    const uint8_t next = rxData[2];
    const uint32_t pgn = ((uint32_t)rxData[7] << 16) |
            ((uint32_t)rxData[6] << 8) | rxData[5];

    J1939Dl_TpRtsSession_t* session = findRtsTxSession(handle, source, dest, pgn);
    if (session == NULL) {
        return;
    }
    if (session->connectionState == J1939DL_TP_DATA_TRANSFER) {
        triggerRtsAbort(handle, session, J1939DL_ABORT_OPEN_SESSION);
        return;
    }
    if (session->connectionState != J1939DL_TP_HOLD_TRANSFER) {
        return;
    }

    if (count == 0U) {
        if (!session->ctsEstablished) {
            return;
        }
        session->waitingTxConfirm = false;
        session->cts.numberOfPacketsToBeSent = 0U;
        session->cts.nextPacketNumber = next;
        session->cts.packetedMessagePgn = pgn;
        session->sentPackets = 0U;
        setTimer(&session->timer, J1939DL_TP_T4_TOUT);
        session->connectionState = J1939DL_TP_HOLD_TRANSFER;
        return;
    }

    if (next == 0U || next > session->rts.totalNumberOfPackets ||
            count > (session->rts.totalNumberOfPackets - next + 1U)) {
        triggerRtsAbort(handle, session, J1939DL_ABORT_RESOURCES);
        return;
    }

    session->waitingTxConfirm = false;
    session->cts.numberOfPacketsToBeSent = count;
    session->cts.nextPacketNumber = next;
    session->cts.packetedMessagePgn = pgn;
    session->packetPointerIndex = next;
    session->sentPackets = 0U;
    session->ctsEstablished = true;
    setTimer(&session->timer, J1939DL_TP_T3_TOUT);
    session->connectionState = J1939DL_TP_DATA_TRANSFER;
}

static void handleEomAckRxFrame(J1939Dl_Handle_t* handle, uint8_t source,
        uint8_t dest, const uint8_t rxData[8]) {
    if (dest != j1939DlGetSourceAddress(handle)) {
        return;
    }

    const uint16_t totalSize =
            (uint16_t)(((uint16_t)rxData[2] << 8) | rxData[1]);
    const uint8_t totalPackets = rxData[3];
    const uint32_t pgn = ((uint32_t)rxData[7] << 16) |
            ((uint32_t)rxData[6] << 8) | rxData[5];

    J1939Dl_TpRtsSession_t* session = findRtsTxSession(handle, source, dest, pgn);
    if (session == NULL) {
        return;
    }
    if ((session->connectionState == J1939DL_TP_DATA_TRANSFER ||
            session->connectionState == J1939DL_TP_HOLD_TRANSFER) &&
            session->txLastPacketSent &&
            totalSize == session->rts.totalMessageSize &&
            totalPackets == session->rts.totalNumberOfPackets) {
        const uint32_t txPgn = session->rts.packetedMessagePgn;
        const uint8_t destAddr = session->host.destinationAddress;
        memset(session, 0, sizeof(*session));
        j1939DlNotifyTxTpMsgResult(handle, txPgn, destAddr, J1939DL_TX_OK);
    }
}

static void handleAbortRxFrame(J1939Dl_Handle_t* handle, uint8_t source,
        uint8_t dest, const uint8_t rxData[8]) {
    if (dest != j1939DlGetSourceAddress(handle)) {
        return;
    }

    const uint32_t pgn = ((uint32_t)rxData[7] << 16) |
            ((uint32_t)rxData[6] << 8) | rxData[5];

    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (!session->activeFlag || session->rts.packetedMessagePgn != pgn) {
            continue;
        }
        if ((session->connectionType == J1939DL_TP_RX &&
                session->host.sourceAddress == source &&
                session->host.destinationAddress == dest) ||
                (session->connectionType == J1939DL_TP_TX &&
                session->host.sourceAddress == dest &&
                session->host.destinationAddress == source)) {
            const bool isTx = (session->connectionType == J1939DL_TP_TX);
            const uint32_t txPgn = session->rts.packetedMessagePgn;
            const uint8_t destAddr = session->host.destinationAddress;
            memset(session, 0, sizeof(*session));
            if (isTx) {
                j1939DlNotifyTxTpMsgResult(handle, txPgn, destAddr,
                        J1939DL_TX_ABORTED);
            }
            return;
        }
    }
}

void j1939DlTpRtsCmRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        const uint8_t rxData[8]) {
    if (handle == NULL || rxData == NULL) {
        return;
    }
    switch (rxData[0]) {
        case J1939DL_TPCM_RTS:
            handleRtsRxFrame(handle, source, dest, rxData);
            break;
        case J1939DL_TPCM_CTS:
            handleCtsRxFrame(handle, source, dest, rxData);
            break;
        case J1939DL_TPCM_EOM_ACK:
            handleEomAckRxFrame(handle, source, dest, rxData);
            break;
        case J1939DL_TPCM_ABORT:
            handleAbortRxFrame(handle, source, dest, rxData);
            break;
        default:
            break;
    }
}

void j1939DlTpRtsDtRxFrameHandler(J1939Dl_Handle_t* handle, uint8_t source, uint8_t dest,
        uint8_t sequence, const uint8_t data[7]) {
    if (handle == NULL || data == NULL || sequence == 0U) {
        return;
    }
    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (!session->activeFlag ||
                session->connectionType != J1939DL_TP_RX ||
                session->host.sourceAddress != source ||
                session->host.destinationAddress != dest) {
            continue;
        }

        const uint16_t packetIndex = (uint16_t)(sequence - 1U);
        if (packetIndex >= J1939DL_TP_MAX_PACKETS) {
            return;
        }

        if (sequence == session->rxNextPacket &&
                sequence <= session->rxWindowEnd &&
                sequence <= session->rts.totalNumberOfPackets) {
            const uint8_t maskIndex = (uint8_t)(packetIndex >> 3);
            const uint8_t maskBit = (uint8_t)(1U << (packetIndex & 7U));
            if (!(session->receivedMask[maskIndex] & maskBit)) {
                session->receivedMask[maskIndex] |= maskBit;
                memcpy(&session->data[packetIndex * J1939DL_TP_PACKED_DATA_SIZE],
                        data, J1939DL_TP_PACKED_DATA_SIZE);
            }
            session->rxWaitFirstPacket = false;
            session->rxNeedRetryCts = false;
            session->rxRetryCount = 0U;
            session->rxNextPacket++;

            if (session->rxNextPacket > session->rts.totalNumberOfPackets) {
                setTimer(&session->timer, J1939DL_TP_TR_TOUT);
                session->endOfMsgAck.totalMessageSize =
                        session->rts.totalMessageSize;
                session->endOfMsgAck.totalNumberOfPackets =
                        session->rts.totalNumberOfPackets;
                session->endOfMsgAck.packetedMessagePgn =
                        session->rts.packetedMessagePgn;
                session->connectionState = J1939DL_TP_CONN_CLOSURE;
            } else {
                setTimer(&session->timer, J1939DL_TP_T1_TOUT);
            }
        } else if (sequence > session->rxNextPacket &&
                sequence <= session->rxWindowEnd &&
                sequence <= session->rts.totalNumberOfPackets) {
            session->rxWaitFirstPacket = false;
            if (sequence == session->rxWindowEnd) {
                session->rxNeedRetryCts = true;
            } else {
                setTimer(&session->timer, J1939DL_TP_T1_TOUT);
            }
        }
        return;
    }
}

void j1939DlTpRtsProcess(J1939Dl_Handle_t* handle) {
    if (handle == NULL || handle->rtsPool.sessions == NULL) {
        return;
    }

    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (!session->activeFlag) {
            continue;
        }

        if (session->connectionType == J1939DL_TP_TX) {
            switch (session->connectionState) {
                case J1939DL_TP_CONN_INIT:
                    if (sendTpRtsCmTxFrame(handle, session) == J1939DL_STATUS_OK) {
                        session->connectionState = J1939DL_TP_HOLD_TRANSFER;
                        session->waitingTxConfirm = handle->useHwTxConfirm;
                        setTimer(&session->timer, J1939DL_TP_T3_TOUT);
                    } else if (hasTimerElapsed(&session->timer)) {
                        const uint32_t txPgn = session->rts.packetedMessagePgn;
                        const uint8_t destAddr = session->host.destinationAddress;
                        memset(session, 0, sizeof(*session));
                        j1939DlNotifyTxTpMsgResult(handle, txPgn, destAddr,
                                J1939DL_TX_TIMEOUT);
                    }
                    break;

                case J1939DL_TP_DATA_TRANSFER: {
                    J1939Dl_TpResult_t result = sendTpRtsDtTxFrame(handle, session,
                            session->packetPointerIndex);
                    if (result == J1939DL_TP_OK) {
                        if (handle->useHwTxConfirm &&
                                session->pendingDtConfirms < UINT8_MAX) {
                            session->pendingDtConfirms++;
                        }
                        if (session->packetPointerIndex ==
                                session->rts.totalNumberOfPackets) {
                            session->txLastPacketSent = true;
                        }
                        session->packetPointerIndex++;
                        session->sentPackets++;
                        setTimer(&session->timer, J1939DL_TP_T3_TOUT);
                        if (session->sentPackets >=
                                session->cts.numberOfPacketsToBeSent ||
                                session->packetPointerIndex >
                                session->rts.totalNumberOfPackets) {
                            session->connectionState =
                                    J1939DL_TP_HOLD_TRANSFER;
                        }
                    } else if (result == J1939DL_TP_QUEUE_FULL) {
                        if (hasTimerElapsed(&session->timer)) {
                            triggerRtsAbort(handle, session,
                                    J1939DL_ABORT_TIMEOUT);
                        }
                    } else {
                        triggerRtsAbort(handle, session,
                                J1939DL_ABORT_RESOURCES);
                    }
                    break;
                }

                case J1939DL_TP_HOLD_TRANSFER:
                    if (hasTimerElapsed(&session->timer)) {
                        triggerRtsAbort(handle, session, J1939DL_ABORT_TIMEOUT);
                    }
                    break;

                case J1939DL_TP_CONN_CLOSURE: {
                    bool closed = false;
                    if (session->connAbort.controlByte == J1939DL_TPCM_ABORT) {
                        if (sendTpConnAbortCmTxFrame(handle, session) ==
                                J1939DL_STATUS_OK ||
                                hasTimerElapsed(&session->timer)) {
                            closed = true;
                        }
                    } else {
                        closed = true;
                    }
                    if (closed) {
                        const uint32_t txPgn = session->rts.packetedMessagePgn;
                        const uint8_t destAddr = session->host.destinationAddress;
                        const J1939Dl_TxResult_t txResult =
                                (session->connAbort.abortReason ==
                                J1939DL_ABORT_TIMEOUT) ?
                                J1939DL_TX_TIMEOUT : J1939DL_TX_ABORTED;
                        memset(session, 0, sizeof(*session));
                        j1939DlNotifyTxTpMsgResult(handle, txPgn, destAddr,
                                txResult);
                    }
                    break;
                }

                default:
                    break;
            }
        } else if (session->connectionType == J1939DL_TP_RX) {
            switch (session->connectionState) {
                case J1939DL_TP_CONN_INIT:
                    if (hasTimerElapsed(&session->timer)) {
                        triggerRtsAbort(handle, session, J1939DL_ABORT_TIMEOUT);
                    } else if (session->rxWindowEnd == 0U) {
                        const uint16_t remaining =
                                session->rts.totalNumberOfPackets;
                        const uint16_t peerLimit =
                                session->rts.maximumNumberOfPackets;
                        const uint16_t limit =
                                (peerLimit < handle->tpDefaultCtsLimit) ?
                                peerLimit : handle->tpDefaultCtsLimit;
                        session->cts.numberOfPacketsToBeSent =
                                (uint8_t)(remaining > limit ? limit : remaining);
                        session->cts.nextPacketNumber = 1U;
                        session->cts.packetedMessagePgn =
                                session->rts.packetedMessagePgn;
                        if (sendTpCtsCmTxFrame(handle, session) == J1939DL_STATUS_OK) {
                            session->rxWindowEnd =
                                    session->cts.numberOfPacketsToBeSent;
                            session->rxWaitFirstPacket = true;
                            session->rxNeedRetryCts = false;
                            session->rxRetryCount = 0U;
                            session->waitingTxConfirm = handle->useHwTxConfirm;
                            session->connectionState = J1939DL_TP_DATA_TRANSFER;
                            setTimer(&session->timer, J1939DL_TP_T2_TOUT);
                        }
                    }
                    break;

                case J1939DL_TP_DATA_TRANSFER: {
                    const bool timerElapsed = hasTimerElapsed(&session->timer);
                    if (session->rxNeedRetryCts ||
                            (timerElapsed &&
                            ((!session->rxWaitFirstPacket &&
                            session->rxNextPacket <= session->rxWindowEnd) ||
                            (session->rxWaitFirstPacket &&
                            session->rxRetryCount > 0U)))) {
                        if (session->rxRetryCount < handle->tpMaxRetries) {
                            session->cts.numberOfPacketsToBeSent = 1U;
                            session->cts.nextPacketNumber =
                                    (uint8_t)session->rxNextPacket;
                            session->cts.packetedMessagePgn =
                                    session->rts.packetedMessagePgn;
                            if (sendTpCtsCmTxFrame(handle, session) ==
                                    J1939DL_STATUS_OK) {
                                session->rxWindowEnd = session->rxNextPacket;
                                session->rxRetryCount++;
                                session->rxNeedRetryCts = false;
                                session->rxWaitFirstPacket = true;
                                session->waitingTxConfirm =
                                        handle->useHwTxConfirm;
                                setTimer(&session->timer, J1939DL_TP_T2_TOUT);
                            } else if (timerElapsed &&
                                    (uint32_t)(j1939PlatformGetTickMs() -
                                    session->timer.startMs) >=
                                    session->timer.durationMs +
                                    J1939DL_TP_TR_TOUT) {
                                triggerRtsAbort(handle, session,
                                        J1939DL_ABORT_TIMEOUT);
                            }
                        } else {
                            triggerRtsAbort(handle, session, J1939DL_ABORT_TIMEOUT);
                        }
                    } else if (session->rxWaitFirstPacket && timerElapsed) {
                        triggerRtsAbort(handle, session, J1939DL_ABORT_TIMEOUT);
                    } else if (session->rxNextPacket > session->rxWindowEnd &&
                            session->rxNextPacket <=
                            session->rts.totalNumberOfPackets) {
                        const uint16_t remaining = (uint16_t)(
                                session->rts.totalNumberOfPackets -
                                (session->rxNextPacket - 1U));
                        const uint16_t peerLimit =
                                session->rts.maximumNumberOfPackets;
                        const uint16_t limit =
                                (peerLimit < handle->tpDefaultCtsLimit) ?
                                peerLimit : handle->tpDefaultCtsLimit;
                        session->cts.numberOfPacketsToBeSent =
                                (uint8_t)(remaining > limit ? limit : remaining);
                        session->cts.nextPacketNumber =
                                (uint8_t)session->rxNextPacket;
                        session->cts.packetedMessagePgn =
                                session->rts.packetedMessagePgn;
                        if (sendTpCtsCmTxFrame(handle, session) == J1939DL_STATUS_OK) {
                            session->rxWindowEnd = (uint16_t)(
                                    session->rxNextPacket +
                                    session->cts.numberOfPacketsToBeSent - 1U);
                            session->rxWaitFirstPacket = true;
                            session->rxNeedRetryCts = false;
                            session->rxRetryCount = 0U;
                            session->waitingTxConfirm = handle->useHwTxConfirm;
                            setTimer(&session->timer, J1939DL_TP_T2_TOUT);
                        } else if (timerElapsed) {
                            triggerRtsAbort(handle, session, J1939DL_ABORT_TIMEOUT);
                        }
                    }
                    break;
                }

                case J1939DL_TP_CONN_CLOSURE:
                    if (session->connAbort.controlByte == J1939DL_TPCM_ABORT) {
                        if (sendTpConnAbortCmTxFrame(handle, session) ==
                                J1939DL_STATUS_OK ||
                                hasTimerElapsed(&session->timer)) {
                            memset(session, 0, sizeof(*session));
                        }
                    } else if (sendTpEndOfMsgAckCmTxFrame(handle, session) ==
                            J1939DL_STATUS_OK) {
                        j1939DlNotifyRxTpMsgComplete(handle,
                                session->rts.packetedMessagePgn,
                                session->host.sourceAddress,
                                session->host.destinationAddress,
                                session->data,
                                session->rts.totalMessageSize);
                        memset(session, 0, sizeof(*session));
                    } else if (hasTimerElapsed(&session->timer)) {
                        memset(session, 0, sizeof(*session));
                    }
                    break;

                default:
                    break;
            }
        }
    }
}

void j1939DlTpRtsOnTxConfirm(J1939Dl_Handle_t* handle, uint32_t pgn,
        uint8_t destAddr, bool success, uint32_t txTimestampMs) {
    if (handle == NULL || handle->rtsPool.sessions == NULL) {
        return;
    }

    for (uint8_t i = 0U; i < handle->rtsPool.count; i++) {
        J1939Dl_TpRtsSession_t* session = &handle->rtsPool.sessions[i];
        if (!session->activeFlag) {
            continue;
        }
        if (pgn == J1939DL_PGN_TP_DT) {
            if (session->connectionType != J1939DL_TP_TX ||
                    session->host.destinationAddress != destAddr ||
                    session->pendingDtConfirms == 0U) {
                continue;
            }
            session->pendingDtConfirms--;
            if (!success) {
                const uint32_t txPgn = session->rts.packetedMessagePgn;
                memset(session, 0, sizeof(*session));
                j1939DlNotifyTxTpMsgResult(handle, txPgn, destAddr,
                        J1939DL_TX_ABORTED);
                return;
            }
            if (session->pendingDtConfirms == 0U &&
                    session->connectionState == J1939DL_TP_HOLD_TRANSFER &&
                    (!session->ctsEstablished ||
                    session->cts.numberOfPacketsToBeSent != 0U)) {
                setTimerAt(&session->timer, txTimestampMs,
                        J1939DL_TP_T3_TOUT);
            }
            return;
        }
        if (!session->waitingTxConfirm) {
            continue;
        }
        if (session->connectionType == J1939DL_TP_TX &&
                session->host.destinationAddress == destAddr) {
            session->waitingTxConfirm = false;
            if (!success) {
                const uint32_t txPgn = session->rts.packetedMessagePgn;
                memset(session, 0, sizeof(*session));
                j1939DlNotifyTxTpMsgResult(handle, txPgn, destAddr,
                        J1939DL_TX_ABORTED);
                return;
            }
            if (session->connectionState == J1939DL_TP_HOLD_TRANSFER &&
                    (!session->ctsEstablished ||
                    session->cts.numberOfPacketsToBeSent != 0U)) {
                setTimerAt(&session->timer, txTimestampMs, J1939DL_TP_T3_TOUT);
            }
            return;
        }
        if (session->connectionType == J1939DL_TP_RX &&
                session->guest.destinationAddress == destAddr) {
            session->waitingTxConfirm = false;
            if (success &&
                    session->connectionState == J1939DL_TP_DATA_TRANSFER &&
                    session->rxWaitFirstPacket) {
                setTimerAt(&session->timer, txTimestampMs, J1939DL_TP_T2_TOUT);
            }
            return;
        }
    }
}
