/*
 * J1939DlQueue.c
 *
 * Per-instance ISR-safe producer/consumer CAN frame queues:
 * - TX priority+FIFO queue: j1939DlEnqueueTxFrame (producer) ->
 *   j1939DlProcessTx (consumer).
 * - RX circular buffer: j1939DlEnqueueRxFrame (ISR producer) ->
 *   j1939DlProcessRx (consumer).
 */

#include "J1939DlInternal.h"
#include <string.h>

void j1939DlQueueReset(J1939Dl_Handle_t* handle) {
    if (handle == NULL) {
        return;
    }
    uint32_t criticalState = j1939DlEnterCritical();
    const uint32_t nextTicket = handle->txQueue.nextTicket;
    memset(&handle->txQueue, 0, sizeof(handle->txQueue));
    for (uint8_t i = 0U; i < (uint8_t)(J1939DL_TX_QUEUE_SIZE - 1U); i++) {
        handle->txQueue.nodes[i].next = (uint8_t)(i + 1U);
    }
    handle->txQueue.nodes[J1939DL_TX_QUEUE_SIZE - 1U].next =
            J1939DL_TX_INDEX_NONE;
    handle->txQueue.freeHead = 0U;
    for (uint8_t p = 0U; p < J1939DL_TX_PRIO_BINS; p++) {
        handle->txQueue.prio[p].head = J1939DL_TX_INDEX_NONE;
        handle->txQueue.prio[p].tail = J1939DL_TX_INDEX_NONE;
    }
    handle->txQueue.priorityBinMask = 0U;
    handle->txQueue.count = 0U;
    handle->txQueue.nextTicket = (nextTicket == 0U) ? 1U : nextTicket;
    handle->txQueue.txInProgress = false;
    memset(handle->txConfirmEntries, 0, sizeof(handle->txConfirmEntries));
    handle->txConfirmHead = 0U;
    handle->txConfirmTail = 0U;
    handle->txConfirmCount = 0U;
    memset(handle->rxEntries, 0, sizeof(handle->rxEntries));
    handle->rxHead = 0U;
    handle->rxTail = 0U;
    handle->rxCount = 0U;
    handle->txQueueFullCount = 0U;
    handle->rxQueueFullCount = 0U;
    j1939DlExitCritical(criticalState);
}

static inline uint8_t findHighestPriorityBin(uint8_t mask) {
    J1939DL_ASSERT(mask != 0U);
    return J1939DL_CTZ8(mask);
}

/* Pop a node from freeHead and append it to its 3-bit priority FIFO bin. */
static inline void enqueueTxNode(J1939Dl_TxQueue_t* txQueue, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    J1939DL_ASSERT(txQueue != NULL);
    J1939DL_ASSERT(txQueue->freeHead < J1939DL_TX_QUEUE_SIZE);
    J1939DL_ASSERT(txQueue->count < J1939DL_TX_QUEUE_SIZE);

    const uint8_t nodeIdx = txQueue->freeHead;
    J1939Dl_TxNode_t* node = &txQueue->nodes[nodeIdx];
    txQueue->freeHead = node->next;

    node->txHeader = header;
    node->dlc = dlc;
    memset(node->txData, 0, sizeof(node->txData));
    if (dlc > 0U) {
        memcpy(node->txData, data, dlc);
    }
    node->ticket = txQueue->nextTicket++;
    if (txQueue->nextTicket == 0U) {
        txQueue->nextTicket = 1U;
    }
    node->next = J1939DL_TX_INDEX_NONE;

    const uint8_t prio = J1939DL_HDR_GET_PRIO(header);
    J1939Dl_TxPrioList_t* bin = &txQueue->prio[prio];
    if (bin->head == J1939DL_TX_INDEX_NONE) {
        bin->head = nodeIdx;
    } else {
        J1939DL_ASSERT(bin->tail < J1939DL_TX_QUEUE_SIZE);
        txQueue->nodes[bin->tail].next = nodeIdx;
    }
    bin->tail = nodeIdx;
    txQueue->priorityBinMask |= (uint8_t)(1U << prio);
    txQueue->count++;
}

J1939Dl_Status_t j1939DlEnqueueTxFrame(J1939Dl_Handle_t* handle, const J1939Dl_t* frame) {
    if (handle == NULL || !handle->isInitialized || frame == NULL) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    if (frame->pdu.dataLength > 8U || frame->pdu.header > J1939DL_CAN_ID_MAX ||
            J1939DL_HDR_GET_EDP(frame->pdu.header) != 0U) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }

    uint32_t criticalState = j1939DlEnterCritical();
    if (handle->txQueue.freeHead == J1939DL_TX_INDEX_NONE) {
        J1939DL_ASSERT(handle->txQueue.count == J1939DL_TX_QUEUE_SIZE);
        handle->txQueueFullCount++;
        j1939DlExitCritical(criticalState);
        return J1939DL_STATUS_QUEUE_FULL;
    }

    enqueueTxNode(&handle->txQueue, frame->pdu.header, frame->pdu.data,
            (uint8_t)frame->pdu.dataLength);
    j1939DlExitCritical(criticalState);
    return J1939DL_STATUS_OK;
}

static bool transmitFrame(J1939Dl_Handle_t* handle) {
    if (handle == NULL || !handle->isInitialized) {
        return false;
    }

    J1939Dl_TxNode_t entry;
    uint8_t prio;
    uint8_t nodeIdx;
    uint32_t criticalState = j1939DlEnterCritical();
    if (handle->txQueue.txInProgress || handle->txQueue.priorityBinMask == 0U) {
        j1939DlExitCritical(criticalState);
        return false;
    }
    prio = findHighestPriorityBin(handle->txQueue.priorityBinMask);
    nodeIdx = handle->txQueue.prio[prio].head;
    J1939DL_ASSERT(nodeIdx < J1939DL_TX_QUEUE_SIZE);
    handle->txQueue.txInProgress = true;
    entry = handle->txQueue.nodes[nodeIdx];
    j1939DlExitCritical(criticalState);

    const bool sent = j1939PlatformTransmit(handle, entry.txHeader,
            entry.txData, entry.dlc);

    criticalState = j1939DlEnterCritical();
    if (sent && handle->txQueue.prio[prio].head == nodeIdx &&
            handle->txQueue.nodes[nodeIdx].ticket == entry.ticket) {
        J1939Dl_TxPrioList_t* bin = &handle->txQueue.prio[prio];
        bin->head = handle->txQueue.nodes[nodeIdx].next;
        if (bin->head == J1939DL_TX_INDEX_NONE) {
            bin->tail = J1939DL_TX_INDEX_NONE;
            handle->txQueue.priorityBinMask &= (uint8_t)(~(1U << prio));
        }
        handle->txQueue.nodes[nodeIdx].next = handle->txQueue.freeHead;
        handle->txQueue.freeHead = nodeIdx;
        handle->txQueue.count--;
    }
    handle->txQueue.txInProgress = false;
    j1939DlExitCritical(criticalState);

    if (sent && !handle->useHwTxConfirm) {
        const uint32_t pgn = j1939DlPgnFromHeader(entry.txHeader);
        if (pgn != J1939DL_PGN_TP_CM && pgn != J1939DL_PGN_TP_DT) {
            const uint8_t destAddr =
                    (J1939DL_HDR_GET_PF(entry.txHeader) >= J1939DL_PDU2_BOUNDARY_MIN) ?
                    J1939DL_GLOBAL_ADDRESS : J1939DL_HDR_GET_PS(entry.txHeader);
            j1939DlNotifyTxFrameResult(handle, pgn, destAddr, J1939DL_TX_OK);
        }
    }
    return sent;
}

J1939Dl_Status_t j1939DlEnqueueRxFrame(J1939Dl_Handle_t* handle,
        const uint32_t* rxHeader, const uint8_t* rxData, uint8_t dlc) {
    if (handle == NULL || !handle->isInitialized || rxHeader == NULL ||
            (rxData == NULL && dlc > 0U) || dlc > 8U ||
            *rxHeader > J1939DL_CAN_ID_MAX) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    uint32_t criticalState = j1939DlEnterCritical();
    if (handle->rxCount >= J1939DL_RX_QUEUE_SIZE) {
        handle->rxQueueFullCount++;
        j1939DlExitCritical(criticalState);
        return J1939DL_STATUS_QUEUE_FULL;
    }
    J1939DL_ASSERT(handle->rxHead < J1939DL_RX_QUEUE_SIZE);
    J1939Dl_RxQueueEntry_t* entry = &handle->rxEntries[handle->rxHead];
    entry->header = *rxHeader;
    entry->dlc = dlc;
    memset(entry->data, 0xFF, sizeof(entry->data));
    if (dlc > 0U) {
        memcpy(entry->data, rxData, dlc);
    }
    handle->rxHead = (uint8_t)((handle->rxHead + 1U) % J1939DL_RX_QUEUE_SIZE);
    handle->rxCount++;
    j1939DlExitCritical(criticalState);
    return J1939DL_STATUS_OK;
}

J1939Dl_Status_t j1939DlGetDiagnostics(const J1939Dl_Handle_t* handle,
        J1939Dl_Diagnostics_t* diagnostics) {
    if (handle == NULL || !handle->isInitialized || diagnostics == NULL) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    uint32_t criticalState = j1939DlEnterCritical();
    diagnostics->txQueueFullCount = handle->txQueueFullCount;
    diagnostics->rxQueueFullCount = handle->rxQueueFullCount;
    j1939DlExitCritical(criticalState);
    return J1939DL_STATUS_OK;
}

uint8_t j1939DlProcessRx(J1939Dl_Handle_t* handle, uint8_t maxFrames) {
    if (handle == NULL || !handle->isInitialized || maxFrames == 0U) {
        return 0U;
    }

    uint32_t criticalState = j1939DlEnterCritical();
    const uint8_t available = handle->rxCount;
    j1939DlExitCritical(criticalState);

    const uint8_t budget = (maxFrames < available) ? maxFrames : available;
    uint8_t processed = 0U;

    for (uint8_t i = 0U; i < budget; i++) {
        J1939Dl_RxQueueEntry_t entry;
        criticalState = j1939DlEnterCritical();
        if (handle->rxCount == 0U) {
            j1939DlExitCritical(criticalState);
            break;
        }
        J1939DL_ASSERT(handle->rxTail < J1939DL_RX_QUEUE_SIZE);
        entry = handle->rxEntries[handle->rxTail];
        handle->rxTail = (uint8_t)((handle->rxTail + 1U) % J1939DL_RX_QUEUE_SIZE);
        handle->rxCount--;
        j1939DlExitCritical(criticalState);

        j1939DlPduDispatchRxFrame(handle, entry.header, entry.data, entry.dlc);
        processed++;
    }

    return processed;
}

uint8_t j1939DlProcessTx(J1939Dl_Handle_t* handle, uint8_t maxFrames) {
    if (handle == NULL || !handle->isInitialized || maxFrames == 0U) {
        return 0U;
    }

    uint32_t criticalState = j1939DlEnterCritical();
    const uint8_t available = handle->txQueue.count;
    j1939DlExitCritical(criticalState);

    if (available == 0U) {
        return 0U;
    }

    const uint8_t budget = (maxFrames < available) ? maxFrames : available;
    uint8_t sentCount = 0U;

    for (uint8_t i = 0U; i < budget; i++) {
        if (!transmitFrame(handle)) {
            break;
        }
        sentCount++;
    }

    return sentCount;
}

J1939Dl_Status_t j1939DlEnqueueTxConfirm(J1939Dl_Handle_t* handle,
        uint32_t txHeader, bool success) {
    if (handle == NULL || !handle->isInitialized ||
            txHeader > J1939DL_CAN_ID_MAX) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    if (!handle->useHwTxConfirm) {
        return J1939DL_STATUS_NOT_READY;
    }

    const uint32_t txTimestampMs = j1939PlatformGetTickMs();
    uint32_t criticalState = j1939DlEnterCritical();
    if (handle->txConfirmCount >= J1939DL_TX_QUEUE_SIZE) {
        j1939DlExitCritical(criticalState);
        return J1939DL_STATUS_QUEUE_FULL;
    }
    J1939DL_ASSERT(handle->txConfirmHead < J1939DL_TX_QUEUE_SIZE);
    J1939Dl_TxConfirmEntry_t* entry =
            &handle->txConfirmEntries[handle->txConfirmHead];
    entry->header = txHeader;
    entry->timestampMs = txTimestampMs;
    entry->success = success;
    handle->txConfirmHead =
            (uint8_t)((handle->txConfirmHead + 1U) % J1939DL_TX_QUEUE_SIZE);
    handle->txConfirmCount++;
    j1939DlExitCritical(criticalState);
    return J1939DL_STATUS_OK;
}

void j1939DlQueueProcessTxConfirm(J1939Dl_Handle_t* handle) {
    if (handle == NULL || !handle->isInitialized || !handle->useHwTxConfirm) {
        return;
    }

    uint32_t criticalState = j1939DlEnterCritical();
    const uint8_t available = handle->txConfirmCount;
    j1939DlExitCritical(criticalState);

    for (uint8_t i = 0U; i < available; i++) {
        J1939Dl_TxConfirmEntry_t entry;
        criticalState = j1939DlEnterCritical();
        if (handle->txConfirmCount == 0U) {
            j1939DlExitCritical(criticalState);
            break;
        }
        J1939DL_ASSERT(handle->txConfirmTail < J1939DL_TX_QUEUE_SIZE);
        entry = handle->txConfirmEntries[handle->txConfirmTail];
        handle->txConfirmTail =
                (uint8_t)((handle->txConfirmTail + 1U) % J1939DL_TX_QUEUE_SIZE);
        handle->txConfirmCount--;
        j1939DlExitCritical(criticalState);

        const uint32_t pgn = j1939DlPgnFromHeader(entry.header);
        const uint8_t destAddr =
                (J1939DL_HDR_GET_PF(entry.header) >= J1939DL_PDU2_BOUNDARY_MIN) ?
                J1939DL_GLOBAL_ADDRESS : J1939DL_HDR_GET_PS(entry.header);

        if (pgn == J1939DL_PGN_TP_CM || pgn == J1939DL_PGN_TP_DT) {
            j1939PlatformLock(handle);
            if (destAddr == J1939DL_GLOBAL_ADDRESS) {
                j1939DlTpBamOnTxConfirm(handle, pgn, entry.success,
                        entry.timestampMs);
            } else {
                j1939DlTpRtsOnTxConfirm(handle, pgn, destAddr, entry.success,
                        entry.timestampMs);
            }
            j1939PlatformUnlock(handle);
        } else {
            const J1939Dl_TxResult_t result = entry.success ?
                    J1939DL_TX_OK : J1939DL_TX_ABORTED;
            j1939DlNotifyTxFrameResult(handle, pgn, destAddr, result);
        }
    }
}
