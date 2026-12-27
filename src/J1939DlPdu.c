/*
 * J1939DlPdu.c
 *
 * SAE J1939-21 PDU header decoding, PDU1 destination-address filtering,
 * incoming frame routing (TP vs application), and standard Data Link PGN
 * builders (Request, Acknowledgment, Proprietary A/A2/B).
 */

#include "J1939DlInternal.h"
#include <string.h>

uint32_t j1939DlPgnFromHeader(uint32_t header) {
    const uint8_t pf = J1939DL_HDR_GET_PF(header);
    const uint8_t dp = J1939DL_HDR_GET_DP(header);
    const uint8_t edp = J1939DL_HDR_GET_EDP(header);
    const uint32_t ps = (pf < J1939DL_PDU2_BOUNDARY_MIN) ? 0U :
            (uint32_t)J1939DL_HDR_GET_PS(header);
    return ((uint32_t)edp << 17) | ((uint32_t)dp << 16) |
            ((uint32_t)pf << 8) | ps;
}

void j1939DlPduDispatchRxFrame(J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t rxData[8], uint8_t dlc) {
    if (handle == NULL || rxData == NULL || dlc > 8U) {
        return;
    }
    /* Reject frames with EDP == 1 (reserved / ISO 15765-3). */
    if (J1939DL_HDR_GET_EDP(header) != 0U) {
        return;
    }

    const uint8_t sourceAddr = J1939DL_HDR_GET_SA(header);
    if (sourceAddr == J1939DL_GLOBAL_ADDRESS) {
        return;
    }
    const uint8_t pf = J1939DL_HDR_GET_PF(header);
    const uint8_t destAddr = (pf >= J1939DL_PDU2_BOUNDARY_MIN) ?
            J1939DL_GLOBAL_ADDRESS : J1939DL_HDR_GET_PS(header);
    const uint8_t localAddr = j1939DlGetSourceAddress(handle);

    if (pf < J1939DL_PDU2_BOUNDARY_MIN &&
            destAddr != localAddr &&
            destAddr != J1939DL_GLOBAL_ADDRESS) {
        return;
    }

    const uint32_t pgn = j1939DlPgnFromHeader(header);

    switch (pgn) {
        case J1939DL_PGN_REQUEST:
            if (dlc < 3U) {
                return;
            }
            j1939DlNotifyRxFrameComplete(handle, pgn, sourceAddr, destAddr, rxData, dlc);
            break;

        case J1939DL_PGN_ACKNOWLEDGMENT:
            if (dlc < 8U) {
                return;
            }
            j1939DlNotifyRxFrameComplete(handle, pgn, sourceAddr, destAddr, rxData, dlc);
            break;

        case J1939DL_PGN_TP_CM:
            if (dlc != 8U) {
                return;
            }
            j1939PlatformLock(handle);
            if (rxData[0] == J1939DL_TPCM_BAM) {
                j1939DlTpBamCmRxFrameHandler(handle, sourceAddr, destAddr, rxData);
            } else {
                j1939DlTpRtsCmRxFrameHandler(handle, sourceAddr, destAddr, rxData);
            }
            j1939PlatformUnlock(handle);
            break;

        case J1939DL_PGN_TP_DT:
            if (dlc != 8U) {
                return;
            }
            j1939PlatformLock(handle);
            if (destAddr == J1939DL_GLOBAL_ADDRESS) {
                j1939DlTpBamDtRxFrameHandler(handle, sourceAddr, destAddr, rxData[0],
                        &rxData[1]);
            } else {
                j1939DlTpRtsDtRxFrameHandler(handle, sourceAddr, destAddr, rxData[0],
                        &rxData[1]);
            }
            j1939PlatformUnlock(handle);
            break;

        default:
            j1939DlNotifyRxFrameComplete(handle, pgn, sourceAddr, destAddr, rxData, dlc);
            break;
    }
}

J1939Dl_Status_t j1939DlSetRequest(J1939Dl_Handle_t* handle,
        uint8_t destinationAddress, uint32_t requestPGN) {
    if (handle == NULL || !handle->isInitialized || !j1939DlIsValidPgn(requestPGN)) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    J1939Dl_t frame = {0};

    frame.pdu.dataLength = 3U;
    frame.pdu.header = J1939DL_HDR_SET(6U, 0U, 234U, destinationAddress,
            j1939DlGetSourceAddress(handle));

    frame.pdu.data[0] = (uint8_t)(requestPGN & 0xFFU);
    frame.pdu.data[1] = (uint8_t)((requestPGN >> 8) & 0xFFU);
    frame.pdu.data[2] = (uint8_t)((requestPGN >> 16) & 0xFFU);

    return j1939DlEnqueueTxFrame(handle, &frame);
}

static J1939Dl_Status_t sendAcknowledgment(J1939Dl_Handle_t* handle,
        uint8_t controlByte, uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN) {
    J1939DL_ASSERT(controlByte <= 3U);
    if (handle == NULL || !handle->isInitialized ||
            requestedAddress == J1939DL_GLOBAL_ADDRESS ||
            !j1939DlIsValidPgn(requestedPGN)) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    J1939Dl_t frame = {0};

    frame.pdu.dataLength = 8U;
    frame.pdu.header = J1939DL_HDR_SET(6U, 0U, 232U, J1939DL_GLOBAL_ADDRESS,
            j1939DlGetSourceAddress(handle));

    frame.pdu.data[0] = controlByte;
    frame.pdu.data[1] = groupFunctionValue;
    frame.pdu.data[2] = 0xFFU;
    frame.pdu.data[3] = 0xFFU;
    frame.pdu.data[4] = requestedAddress;
    frame.pdu.data[5] = (uint8_t)(requestedPGN & 0xFFU);
    frame.pdu.data[6] = (uint8_t)((requestedPGN >> 8) & 0xFFU);
    frame.pdu.data[7] = (uint8_t)((requestedPGN >> 16) & 0xFFU);

    return j1939DlEnqueueTxFrame(handle, &frame);
}

J1939Dl_Status_t j1939DlSetAck0(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN) {
    return sendAcknowledgment(handle, 0U, groupFunctionValue, requestedAddress,
            requestedPGN);
}

J1939Dl_Status_t j1939DlSetAck1(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN) {
    return sendAcknowledgment(handle, 1U, groupFunctionValue, requestedAddress,
            requestedPGN);
}

J1939Dl_Status_t j1939DlSetAck2(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN) {
    return sendAcknowledgment(handle, 2U, groupFunctionValue, requestedAddress,
            requestedPGN);
}

J1939Dl_Status_t j1939DlSetAck3(J1939Dl_Handle_t* handle,
        uint8_t groupFunctionValue, uint8_t requestedAddress,
        uint32_t requestedPGN) {
    return sendAcknowledgment(handle, 3U, groupFunctionValue, requestedAddress,
            requestedPGN);
}

static J1939Dl_Status_t sendProprietary(J1939Dl_Handle_t* handle, uint8_t dp,
        uint8_t pf, uint8_t ps, const uint8_t* data, uint16_t dataLength) {
    J1939DL_ASSERT(dp <= 1U);
    if (handle == NULL || !handle->isInitialized ||
            (data == NULL && dataLength > 0U)) {
        return J1939DL_STATUS_INVALID_ARGUMENT;
    }
    const uint8_t destAddr = (pf >= J1939DL_PDU2_BOUNDARY_MIN) ?
            J1939DL_GLOBAL_ADDRESS : ps;
    const uint32_t pgn = ((uint32_t)dp << 16) | ((uint32_t)pf << 8) |
            ((pf >= J1939DL_PDU2_BOUNDARY_MIN) ? (uint32_t)ps : 0U);
    return j1939DlEnqueueTxMsg(handle, pgn, destAddr, 6U, data, dataLength);
}

J1939Dl_Status_t j1939DlSetProprietaryA(J1939Dl_Handle_t* handle,
        uint8_t destinationAddress, const uint8_t* data, uint16_t dataLength) {
    return sendProprietary(handle, 0U, 239U, destinationAddress, data,
            dataLength);
}

J1939Dl_Status_t j1939DlSetProprietaryA2(J1939Dl_Handle_t* handle,
        uint8_t destinationAddress, const uint8_t* data, uint16_t dataLength) {
    return sendProprietary(handle, 1U, 239U, destinationAddress, data,
            dataLength);
}

J1939Dl_Status_t j1939DlSetProprietaryB(J1939Dl_Handle_t* handle,
        uint8_t groupExtension, const uint8_t* data, uint16_t dataLength) {
    return sendProprietary(handle, 0U, 255U, groupExtension, data, dataLength);
}
