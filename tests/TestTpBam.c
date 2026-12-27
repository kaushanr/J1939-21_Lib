#include "unity.h"
#include "J1939Dl.h"
#include "MockPlatform.h"
#include <string.h>

static J1939Dl_Handle_t bus;
static J1939Dl_TpBamSession_t bamPool[2];

static uint32_t txHeaders[32];
static uint8_t txData[32][8];
static uint32_t txCount = 0;

static uint32_t tpRxCount = 0;
static uint32_t tpRxPgn = 0;
static uint8_t tpRxSa = 0;
static uint16_t tpRxLen = 0;
static uint8_t tpRxData[J1939DL_TP_MAX_DATA_LENGTH];
static uint32_t tpRxHistPgn[4];
static uint8_t tpRxHistFirstByte[4];
static uint8_t tpRxHistLastByte[4];

static uint32_t bamTxServicedCount = 0;
static uint32_t bamTxServicedPgn = 0;
static uint8_t bamTxServicedDa = 0;
static J1939Dl_TxResult_t bamTxServicedResult = J1939DL_TX_ABORTED;

static void mockOnBamTxServiced(uint32_t pgn, uint8_t destAddr,
        J1939Dl_TxResult_t result, void* userCtx) {
    (void)userCtx;
    bamTxServicedCount++;
    bamTxServicedPgn = pgn;
    bamTxServicedDa = destAddr;
    bamTxServicedResult = result;
}

static bool captureTx(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    (void)handle;
    (void)dlc;
    if (txCount < 32U) {
        txHeaders[txCount] = header;
        memcpy(txData[txCount], data, 8);
        txCount++;
    }
    return true;
}

static void mockOnRxTp(uint32_t pgn, uint8_t sourceAddr,
        uint8_t destAddr, const uint8_t* data, uint16_t dataLength,
        void* userCtx) {
    (void)destAddr;
    (void)userCtx;
    if (tpRxCount < 4U) {
        tpRxHistPgn[tpRxCount] = pgn;
        tpRxHistFirstByte[tpRxCount] =
                (data != NULL && dataLength > 0U) ? data[0] : 0U;
        tpRxHistLastByte[tpRxCount] =
                (data != NULL && dataLength > 0U) ?
                data[dataLength - 1U] : 0U;
    }
    tpRxCount++;
    tpRxPgn = pgn;
    tpRxSa = sourceAddr;
    tpRxLen = dataLength;
    if (data != NULL && dataLength <= sizeof(tpRxData)) {
        memcpy(tpRxData, data, dataLength);
    }
}

void setUp(void) {
    mockPlatformReset();
    mockSetTxHandler(captureTx);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .bamPool = J1939DL_BAM_POOL(bamPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnBamTxServiced,
            }));

    txCount = 0;
    memset(txHeaders, 0, sizeof(txHeaders));
    memset(txData, 0, sizeof(txData));

    tpRxCount = 0;
    tpRxPgn = 0;
    tpRxSa = 0;
    tpRxLen = 0;
    memset(tpRxData, 0, sizeof(tpRxData));
    memset(tpRxHistPgn, 0, sizeof(tpRxHistPgn));
    memset(tpRxHistFirstByte, 0, sizeof(tpRxHistFirstByte));
    memset(tpRxHistLastByte, 0, sizeof(tpRxHistLastByte));

    bamTxServicedCount = 0;
    bamTxServicedPgn = 0;
    bamTxServicedDa = 0;
    bamTxServicedResult = J1939DL_TX_ABORTED;
}

void tearDown(void) {
    TEST_ASSERT_EQUAL_UINT32(0U, mockCriticalDepth());
}

static void testBamRejectsNonGlobalDest(void) {
    uint32_t badBamHdr = 0x1CEC56F4U;
    uint8_t bam[8] = {J1939DL_TPCM_BAM, 14U, 0U, 2U, 0xFFU, 0x01U, 0xFFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &badBamHdr, bam, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    uint32_t dtHdr = 0x1CEBFFF4U;
    uint8_t dt1[8] = {1U, 1U, 2U, 3U, 4U, 5U, 6U, 7U};
    uint8_t dt2[8] = {2U, 8U, 9U, 10U, 11U, 12U, 13U, 14U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(0U, tpRxCount);
}

static void testBamRxDiscardsOnSeqError(void) {
    uint32_t bamHdr = 0x1CECFFF4U;
    uint32_t dtHdr = 0x1CEBFFF4U;
    uint8_t bam[8] = {J1939DL_TPCM_BAM, 18U, 0U, 3U, 0xFFU, 0x01U, 0xFFU, 0x00U};
    uint8_t dt1[8] = {1U, 1U, 2U, 3U, 4U, 5U, 6U, 7U};
    uint8_t dt3[8] = {3U, 15U, 16U, 17U, 18U, 0xFFU, 0xFFU, 0xFFU};
    uint8_t dt2[8] = {2U, 8U, 9U, 10U, 11U, 12U, 13U, 14U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamHdr, bam, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt3, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, tpRxCount);
}

static void testBamTxClosesAfterLastPacket(void) {
    uint8_t payload[14];
    memset(payload, 0x22U, sizeof(payload));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS, 7U, payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(50U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(50U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(3U, txCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF02U, J1939DL_GLOBAL_ADDRESS, 7U, payload, (uint16_t)sizeof(payload)));
}

static void testBamRxHappyPathAndT1Timeout(void) {
    uint32_t bamHdr = 0x1CECFFF4U;
    uint32_t dtHdr = 0x1CEBFFF4U;
    uint8_t bam[8] = {J1939DL_TPCM_BAM, 10U, 0U, 2U, 0xFFU, 0x05U, 0xFFU, 0x00U};
    uint8_t dt1[8] = {1U, 10U, 20U, 30U, 40U, 50U, 60U, 70U};
    uint8_t dt2[8] = {2U, 80U, 90U, 100U, 0xFFU, 0xFFU, 0xFFU, 0xFFU};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamHdr, bam, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(600U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, tpRxCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF05U, tpRxPgn);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, tpRxSa);
    TEST_ASSERT_EQUAL_UINT16(10U, tpRxLen);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamHdr, bam, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(800U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpRxCount);
}

static void testBamTxServicedCallbacks(void) {
    uint8_t payload[14];
    memset(payload, 0x33U, sizeof(payload));

    /* 1. Happy path fires J1939DL_TX_OK after the last TP.DT packet. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS, 7U,
            payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(50U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, bamTxServicedCount);
    mockAdvanceMs(50U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, bamTxServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF01U, bamTxServicedPgn);
    TEST_ASSERT_EQUAL_HEX8(J1939DL_GLOBAL_ADDRESS, bamTxServicedDa);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_OK, bamTxServicedResult);

    /* 2. Exceeding BAM max gap fires J1939DL_TX_TIMEOUT. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF02U, J1939DL_GLOBAL_ADDRESS, 7U,
            payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(250U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, bamTxServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF02U, bamTxServicedPgn);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, bamTxServicedResult);
}

static void testBamHwTxConfirmTimingAndAbort(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .bamPool = J1939DL_BAM_POOL(bamPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnBamTxServiced,
                .useHwTxConfirm = true,
            }));

    uint8_t payload[10];
    memset(payload, 0x33U, sizeof(payload));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS, 7U,
            payload, (uint16_t)sizeof(payload)));

    /* Queues TP.CM_BAM at t=0, then waits for HW ACK. */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);

    /* Wire ACK arrives at t=20ms: DT1 must wait until t=70ms (20+50). */
    mockAdvanceMs(20U);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECFF56U, true));
    mockAdvanceMs(40U); /* t=60ms < 70ms */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);

    mockAdvanceMs(10U); /* t=70ms */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, txCount); /* DT1 queued */
    mockAdvanceMs(5U); /* t=75ms */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CEBFF56U, true));
    mockAdvanceMs(50U); /* t=125ms */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(3U, txCount); /* DT2 queued */
    /* TX_OK must NOT fire until DT2's wire ACK arrives. */
    TEST_ASSERT_EQUAL_UINT32(0U, bamTxServicedCount);

    mockAdvanceMs(5U); /* t=130ms */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CEBFF56U, true));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, bamTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_OK, bamTxServicedResult);

    /* Hardware abort on TP.CM_BAM closes session with J1939DL_TX_ABORTED. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF02U, J1939DL_GLOBAL_ADDRESS, 7U,
            payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECFF56U, false));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, bamTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_ABORTED, bamTxServicedResult);
}

static void testConcurrentRtsAndBamFromSameSa(void) {
    J1939Dl_TpRtsSession_t rtsPool[2];
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .bamPool = J1939DL_BAM_POOL(bamPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnBamTxServiced,
            }));

    uint32_t rtsCmHdr = 0x1CEC56F4U;
    uint32_t rtsDtHdr = 0x1CEB56F4U;
    uint32_t bamCmHdr = 0x1CECFFF4U;
    uint32_t bamDtHdr = 0x1CEBFFF4U;

    uint8_t rts[8] = {J1939DL_TPCM_RTS, 10U, 0U, 2U, 2U, 0x00U, 0xEFU, 0x00U};
    uint8_t bam[8] = {J1939DL_TPCM_BAM, 10U, 0U, 2U, 0xFFU, 0x05U, 0xFFU, 0x00U};
    uint8_t rtsDt1[8] = {1U, 0xA1U, 0xA2U, 0xA3U, 0xA4U, 0xA5U, 0xA6U, 0xA7U};
    uint8_t rtsDt2[8] = {2U, 0xA8U, 0xA9U, 0xAAU, 0xFFU, 0xFFU, 0xFFU, 0xFFU};
    uint8_t bamDt1[8] = {1U, 0xB1U, 0xB2U, 0xB3U, 0xB4U, 0xB5U, 0xB6U, 0xB7U};
    uint8_t bamDt2[8] = {2U, 0xB8U, 0xB9U, 0xBAU, 0xFFU, 0xFFU, 0xFFU, 0xFFU};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &rtsCmHdr, rts, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamCmHdr, bam, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    /* Interleave packets from the same source address 0xF4. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &rtsDtHdr, rtsDt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamDtHdr, bamDt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamDtHdr, bamDt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpRxCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF05U, tpRxPgn);
    TEST_ASSERT_EQUAL_HEX8(0xB1U, tpRxData[0]);
    TEST_ASSERT_EQUAL_HEX8(0xBAU, tpRxData[9]);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &rtsDtHdr, rtsDt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, tpRxCount);
    TEST_ASSERT_EQUAL_HEX32(0x00EF00U, tpRxPgn);
    TEST_ASSERT_EQUAL_HEX8(0xA1U, tpRxData[0]);
    TEST_ASSERT_EQUAL_HEX8(0xAAU, tpRxData[9]);
}

static bool rejectTx(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    (void)handle;
    (void)header;
    (void)data;
    (void)dlc;
    return false;
}

static void testBamRejectsInvalidPacketedPgn(void) {
    uint32_t bamHdr = 0x1CECFFF4U;
    uint32_t dtHdr = 0x1CEBFFF4U;
    /* 1. PDU1 with non-zero PS low byte (0x00EF56). */
    uint8_t bamBadPdu1[8] = {
        J1939DL_TPCM_BAM, 10U, 0U, 2U, 0xFFU, 0x56U, 0xEFU, 0x00U
    };
    /* 2. EDP == 1 (0x02FF01). */
    uint8_t bamBadEdp[8] = {
        J1939DL_TPCM_BAM, 10U, 0U, 2U, 0xFFU, 0x01U, 0xFFU, 0x02U
    };
    uint8_t dt1[8] = {1U, 1U, 2U, 3U, 4U, 5U, 6U, 7U};
    uint8_t dt2[8] = {2U, 8U, 9U, 10U, 0xFFU, 0xFFU, 0xFFU, 0xFFU};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamHdr, bamBadPdu1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamHdr, bamBadEdp, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(0U, tpRxCount);
}

static void testBamBackToBackSameSaSingleBatch(void) {
    uint32_t bamHdr = 0x1CECFFF4U;
    uint32_t dtHdr = 0x1CEBFFF4U;

    uint8_t bam1[8] = {J1939DL_TPCM_BAM, 10U, 0U, 2U, 0xFFU, 0x01U, 0xFFU, 0x00U};
    uint8_t b1Dt1[8] = {1U, 0x11U, 0x12U, 0x13U, 0x14U, 0x15U, 0x16U, 0x17U};
    uint8_t b1Dt2[8] = {2U, 0x18U, 0x19U, 0x1AU, 0xFFU, 0xFFU, 0xFFU, 0xFFU};

    uint8_t bam2[8] = {J1939DL_TPCM_BAM, 10U, 0U, 2U, 0xFFU, 0x02U, 0xFFU, 0x00U};
    uint8_t b2Dt1[8] = {1U, 0x21U, 0x22U, 0x23U, 0x24U, 0x25U, 0x26U, 0x27U};
    uint8_t b2Dt2[8] = {2U, 0x28U, 0x29U, 0x2AU, 0xFFU, 0xFFU, 0xFFU, 0xFFU};

    /* Enqueue both complete BAM sequences before draining in one ProcessRx. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamHdr, bam1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, b1Dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, b1Dt2, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &bamHdr, bam2, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, b2Dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, b2Dt2, 8U));

    TEST_ASSERT_EQUAL_UINT8(6U, j1939DlProcessRx(&bus, J1939DL_RX_QUEUE_SIZE));
    TEST_ASSERT_EQUAL_UINT32(2U, tpRxCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF01U, tpRxHistPgn[0]);
    TEST_ASSERT_EQUAL_HEX8(0x11U, tpRxHistFirstByte[0]);
    TEST_ASSERT_EQUAL_HEX8(0x1AU, tpRxHistLastByte[0]);
    TEST_ASSERT_EQUAL_HEX32(0x00FF02U, tpRxHistPgn[1]);
    TEST_ASSERT_EQUAL_HEX8(0x21U, tpRxHistFirstByte[1]);
    TEST_ASSERT_EQUAL_HEX8(0x2AU, tpRxHistLastByte[1]);
}

static void testBamTxBusOffConnInitAndHwConfirmMaxGap(void) {
    /* 1. Permanently full txQueue in BAM CONN_INIT times out and frees slot. */
    mockSetTxHandler(rejectTx);
    uint8_t dummy[1] = {0U};
    for (uint8_t i = 0U; i < J1939DL_TX_QUEUE_SIZE; i++) {
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00FF00U, J1939DL_GLOBAL_ADDRESS,
                6U, dummy, 1U));
    }
    uint8_t payload[10];
    memset(payload, 0x77U, sizeof(payload));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF10U, J1939DL_GLOBAL_ADDRESS, 7U,
            payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, bamTxServicedCount);

    mockAdvanceMs(201U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, bamTxServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF10U, bamTxServicedPgn);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, bamTxServicedResult);

    /* 2. Under useHwTxConfirm, queuing DT does not extend maxInterFrameInterval. */
    mockSetTxHandler(captureTx);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .bamPool = J1939DL_BAM_POOL(bamPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnBamTxServiced,
                .useHwTxConfirm = true,
            }));
    bamTxServicedCount = 0U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF11U, J1939DL_GLOBAL_ADDRESS, 7U,
            payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    /* Confirm TP.CM_BAM at t=0 -> DT1 wire-ACK deadline is t=201ms. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECFF56U, true));
    mockAdvanceMs(150U); /* t=150ms: DT1 queued, but NO wire ACK arrives */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, bamTxServicedCount);

    mockAdvanceMs(51U); /* t=201ms: max gap from TP.CM_BAM wire ACK expires! */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, bamTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, bamTxServicedResult);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testBamRejectsNonGlobalDest);
    RUN_TEST(testBamRxDiscardsOnSeqError);
    RUN_TEST(testBamTxClosesAfterLastPacket);
    RUN_TEST(testBamRxHappyPathAndT1Timeout);
    RUN_TEST(testBamTxServicedCallbacks);
    RUN_TEST(testBamHwTxConfirmTimingAndAbort);
    RUN_TEST(testConcurrentRtsAndBamFromSameSa);
    RUN_TEST(testBamRejectsInvalidPacketedPgn);
    RUN_TEST(testBamBackToBackSameSaSingleBatch);
    RUN_TEST(testBamTxBusOffConnInitAndHwConfirmMaxGap);
    return UNITY_END();
}
