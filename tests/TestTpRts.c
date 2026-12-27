#include "unity.h"
#include "J1939Dl.h"
#include "MockPlatform.h"
#include <string.h>

static J1939Dl_Handle_t bus;
static J1939Dl_TpRtsSession_t rtsPool[4];

static uint32_t txHeaders[32];
static uint8_t txData[32][8];
static uint32_t txCount = 0;

static uint32_t tpRxCount = 0;
static uint32_t tpRxPgn = 0;
static uint8_t tpRxSa = 0;
static uint8_t tpRxDa = 0;
static uint16_t tpRxLen = 0;
static uint8_t tpRxData[J1939DL_TP_MAX_DATA_LENGTH];

static uint32_t tpTxServicedCount = 0;
static uint32_t tpTxServicedPgn = 0;
static uint8_t tpTxServicedDa = 0;
static J1939Dl_TxResult_t tpTxServicedResult = J1939DL_TX_ABORTED;
static bool tpTxChainNext = false;

static void mockOnTpTxServiced(uint32_t pgn, uint8_t destAddr,
        J1939Dl_TxResult_t result, void* userCtx) {
    (void)userCtx;
    tpTxServicedCount++;
    tpTxServicedPgn = pgn;
    tpTxServicedDa = destAddr;
    tpTxServicedResult = result;
    if (tpTxChainNext) {
        tpTxChainNext = false;
        uint8_t nextPayload[10];
        memset(nextPayload, 0x99U, sizeof(nextPayload));
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, nextPayload,
                (uint16_t)sizeof(nextPayload)));
    }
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
    (void)userCtx;
    tpRxCount++;
    tpRxPgn = pgn;
    tpRxSa = sourceAddr;
    tpRxDa = destAddr;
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
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnTpTxServiced,
            }));

    txCount = 0;
    memset(txHeaders, 0, sizeof(txHeaders));
    memset(txData, 0, sizeof(txData));

    tpRxCount = 0;
    tpRxPgn = 0;
    tpRxSa = 0;
    tpRxDa = 0;
    tpRxLen = 0;
    memset(tpRxData, 0, sizeof(tpRxData));

    tpTxServicedCount = 0;
    tpTxServicedPgn = 0;
    tpTxServicedDa = 0;
    tpTxServicedResult = J1939DL_TX_ABORTED;
    tpTxChainNext = false;
}

void tearDown(void) {
    TEST_ASSERT_EQUAL_UINT32(0U, mockCriticalDepth());
}

static void testTpQueueRtsSendsCmRts(void) {
    uint8_t payload[20];
    for (uint8_t i = 0; i < sizeof(payload); i++) {
        payload[i] = (uint8_t)(i + 1U);
    }

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload, (uint16_t)sizeof(payload)));

    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_HEX32(J1939DL_PGN_TP_CM, j1939DlPgnFromHeader(txHeaders[0]));
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_RTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(20U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(0U, txData[0][2]);
    TEST_ASSERT_EQUAL_UINT8(3U, txData[0][3]);
}

static void testTpTxRetransmitsOnCts(void) {
    uint8_t payload[18];
    for (uint8_t i = 0; i < sizeof(payload); i++) {
        payload[i] = (uint8_t)(0x10U + i);
    }

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint32_t ctsHdr = 0x1CEC56F4U;
    uint8_t cts1[8] = {J1939DL_TPCM_CTS, 3U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, cts1, 8U));
    for (int i = 0; i < 4; i++) {
        j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    }
    TEST_ASSERT_EQUAL_UINT32(3U, txCount);
    txCount = 0;

    uint8_t ctsRetry[8] = {J1939DL_TPCM_CTS, 1U, 2U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, ctsRetry, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_HEX32(J1939DL_PGN_TP_DT, j1939DlPgnFromHeader(txHeaders[0]));
    TEST_ASSERT_EQUAL_UINT8(2U, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(&payload[7], &txData[0][1], 7);
}

static void testTpRxRetriesOnGap(void) {
    uint32_t cmHdr = 0x1CEC56F4U;
    uint32_t dtHdr = 0x1CEB56F4U;
    uint8_t rts[8] = {J1939DL_TPCM_RTS, 18U, 0U, 3U, 3U, 0x00U, 0xEFU, 0x00U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(3U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][2]);
    txCount = 0;

    uint8_t dt1[8] = {1U, 10U, 11U, 12U, 13U, 14U, 15U, 16U};
    uint8_t dt3[8] = {3U, 24U, 25U, 26U, 27U, 0xFFU, 0xFFU, 0xFFU};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt3, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(2U, txData[0][2]);
    txCount = 0;

    uint8_t dt2[8] = {2U, 17U, 18U, 19U, 20U, 21U, 22U, 23U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(3U, txData[0][2]);
    txCount = 0;

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt3, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_EOM_ACK, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT32(1U, tpRxCount);
    TEST_ASSERT_EQUAL_HEX32(0x00EF00U, tpRxPgn);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, tpRxSa);
    TEST_ASSERT_EQUAL_HEX8(0x56U, tpRxDa);
    TEST_ASSERT_EQUAL_UINT16(18U, tpRxLen);
}

static void testTpTxT3NotCutByT4(void) {
    uint8_t payload[18];
    memset(payload, 0xAAU, sizeof(payload));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    mockAdvanceMs(1100U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    mockAdvanceMs(200U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_TIMEOUT, txData[0][1]);
}

static void testTpTimerRollover(void) {
    uint8_t payload[18];
    memset(payload, 0x55U, sizeof(payload));

    mockSetTickMs(UINT32_MAX - 100U);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    mockAdvanceMs(1100U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    mockAdvanceMs(200U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_TIMEOUT, txData[0][1]);
}

static void testTpRtsRejectsMaxPacketsOne(void) {
    uint32_t cmHdr = 0x1CEC56F4U;
    uint8_t rts[8] = {J1939DL_TPCM_RTS, 18U, 0U, 3U, 1U, 0x00U, 0xEFU, 0x00U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_RESOURCES, txData[0][1]);
}

static void testTpCtsZeroIgnoredBeforeEst(void) {
    uint8_t payload[18];
    memset(payload, 0x33U, sizeof(payload));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint32_t ctsHdr = 0x1CEC56F4U;
    uint8_t ctsHold[8] = {J1939DL_TPCM_CTS, 0U, 0xFFU, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, ctsHold, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    mockAdvanceMs(1100U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);
}

static void testTpStrayCtsAbortsTransfer(void) {
    uint8_t payload[18];
    memset(payload, 0x44U, sizeof(payload));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint32_t ctsHdr = 0x1CEC56F4U;
    uint8_t cts1[8] = {J1939DL_TPCM_CTS, 3U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, cts1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint8_t cts2[8] = {J1939DL_TPCM_CTS, 1U, 2U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, cts2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_OPEN_SESSION, txData[0][1]);
}

static void testTpCmIgnoresWrongDest(void) {
    uint8_t payload[18];
    memset(payload, 0x77U, sizeof(payload));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload, (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint32_t badHdr = 0x1CECFFF4U;
    uint8_t cts[8] = {J1939DL_TPCM_CTS, 3U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &badHdr, cts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);
}

static void testTpQueuePdu2SpecificUsesRts(void) {
    uint8_t payload[20];
    memset(payload, 0x66U, sizeof(payload));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FEEBU, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x1CECF456U, txHeaders[0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_RTS, txData[0][0]);
    TEST_ASSERT_EQUAL_HEX8(0xEBU, txData[0][5]);
    TEST_ASSERT_EQUAL_HEX8(0xFEU, txData[0][6]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, txData[0][7]);
}

static void testTpDisabledOnCoreOnlyHandle(void) {
    J1939Dl_Handle_t coreOnly;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&coreOnly, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
            }));

    uint8_t payload[18] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_NOT_READY,
            j1939DlEnqueueTxMsg(&coreOnly, 0x00EF00U, 0xF4U, 7U, payload, 18U));

    /* Incoming RTS on a no-RTS bus replies with Conn_Abort immediately. */
    uint32_t cmHdr = 0x1CEC56F4U;
    uint8_t rts[8] = {J1939DL_TPCM_RTS, 18U, 0U, 3U, 3U, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&coreOnly, &cmHdr, rts, 8U));
    j1939DlProcess(&coreOnly, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
}

static void testTpTxServicedCallbacks(void) {
    uint8_t payload[14];
    memset(payload, 0x55U, sizeof(payload));
    uint32_t cmHdr = 0x1CEC56F4U;

    /* 1. EndOfMsgACK fires J1939DL_TX_OK and frees session for chaining. */
    tpTxChainNext = true;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    uint8_t cts[8] = {J1939DL_TPCM_CTS, 2U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, cts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* Sends DT1 */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* Sends DT2 */
    uint8_t ack[8] = {J1939DL_TPCM_EOM_ACK, 14U, 0U, 2U, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, ack, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00EF00U, tpTxServicedPgn);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, tpTxServicedDa);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_OK, tpTxServicedResult);

    /* 2. Remote Conn_Abort on the chained session fires J1939DL_TX_ABORTED. */
    uint8_t abort[8] = {J1939DL_TPCM_ABORT, 1U, 0xFFU, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, abort, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_ABORTED, tpTxServicedResult);

    /* 3. T3 timeout fires J1939DL_TX_TIMEOUT. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(1300U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* Enters CONN_CLOSURE and queues Conn_Abort */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* Closes session and dispatches timeout callback */
    TEST_ASSERT_EQUAL_UINT32(3U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, tpTxServicedResult);
}

static void testRtsHwTxConfirmT3AnchorAndAbort(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnTpTxServiced,
                .useHwTxConfirm = true,
            }));

    uint8_t payload[10];
    memset(payload, 0x44U, sizeof(payload));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    /* RTS queued at t=0; wire ACK arrives at t=200ms -> T3 expires at 1450ms. */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(200U); /* t=200ms */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECF456U, true));
    mockAdvanceMs(1100U); /* t=1300ms < 1450ms -> must NOT time out yet */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, tpTxServicedCount);

    mockAdvanceMs(150U); /* t=1450ms -> T3 expires */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, tpTxServicedResult);

    /* Hardware abort on RTS closes session with J1939DL_TX_ABORTED. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECF456U, false));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_ABORTED, tpTxServicedResult);
}

static void testTpMultiWindowFastCtsNoFalseAbort(void) {
    uint8_t payload[28];
    for (uint8_t i = 0; i < sizeof(payload); i++) {
        payload[i] = (uint8_t)(i + 1U);
    }

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint32_t ctsHdr = 0x1CEC56F4U;
    uint8_t cts1[8] = {J1939DL_TPCM_CTS, 2U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, cts1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* DT1 */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* DT2 -> HOLD immediately */
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);
    txCount = 0;

    /* Next CTS arrives immediately before any extra j1939DlProcessTp() tick. */
    uint8_t cts2[8] = {J1939DL_TPCM_CTS, 2U, 3U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, cts2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* DT3 */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* DT4 */
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);
    TEST_ASSERT_EQUAL_UINT8(3U, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(4U, txData[1][0]);

    /* Retransmit earlier packet 2, then EOM_ACK must still close with TX_OK. */
    uint8_t ctsRetry[8] = {J1939DL_TPCM_CTS, 1U, 2U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, ctsRetry, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* DT2 */

    uint8_t ack[8] = {J1939DL_TPCM_EOM_ACK, 28U, 0U, 4U, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, ack, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_OK, tpTxServicedResult);
}

static void testTpRxMidWindowGapWaitsForWindowEnd(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .tpDefaultCtsLimit = 4U,
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnTpTxServiced,
            }));

    uint32_t cmHdr = 0x1CEC56F4U;
    uint32_t dtHdr = 0x1CEB56F4U;
    /* Remote advertises maxPackets=200; local tpDefaultCtsLimit=4 must cap CTS to 4. */
    uint8_t rts[8] = {J1939DL_TPCM_RTS, 28U, 0U, 4U, 200U, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(4U, txData[0][1]);
    txCount = 0;

    uint8_t dt1[8] = {1U, 1U, 2U, 3U, 4U, 5U, 6U, 7U};
    uint8_t dt3[8] = {3U, 15U, 16U, 17U, 18U, 19U, 20U, 21U};
    uint8_t dt4[8] = {4U, 22U, 23U, 24U, 25U, 26U, 27U, 28U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt3, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    /* Must NOT send CTS mid-burst before window end (seq 4) or T1 timeout. */
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt4, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(2U, txData[0][2]);
}

static void testTpCtsZeroHoldAndT4Timeout(void) {
    uint8_t payload[28];
    memset(payload, 0x33U, sizeof(payload));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    uint32_t ctsHdr = 0x1CEC56F4U;
    uint8_t cts1[8] = {J1939DL_TPCM_CTS, 2U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, cts1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint8_t ctsHold[8] = {J1939DL_TPCM_CTS, 0U, 0xFFU, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, ctsHold, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(500U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    /* Second CTS(0) refreshes T4 = 1050 ms. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, ctsHold, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(900U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    mockAdvanceMs(200U); /* 1100 ms > T4 (1050 ms) */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_TIMEOUT, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, tpTxServicedResult);
}

static void testTpDuplicateRtsSameAndDiffPgn(void) {
    uint32_t cmHdr = 0x1CEC56F4U;
    uint8_t rts1[8] = {J1939DL_TPCM_RTS, 18U, 0U, 3U, 3U, 0x00U, 0xEFU, 0x00U};
    uint8_t rts2[8] = {J1939DL_TPCM_RTS, 14U, 0U, 2U, 2U, 0x00U, 0xEFU, 0x00U};
    uint8_t rtsDiff[8] = {J1939DL_TPCM_RTS, 14U, 0U, 2U, 2U, 0x00U, 0xEEU, 0x00U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    /* Same SA + same PGN: silently abandon previous session and send new CTS. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(2U, txData[0][1]);
    txCount = 0;

    /* Same SA + different PGN: abort new session with OPEN_SESSION (reason 1). */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rtsDiff, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_OPEN_SESSION, txData[0][1]);
}

static void testTpRxT1T2TimeoutsAndRetryLimit(void) {
    uint32_t cmHdr = 0x1CEC56F4U;
    uint32_t dtHdr = 0x1CEB56F4U;
    uint8_t rts[8] = {J1939DL_TPCM_RTS, 18U, 0U, 3U, 3U, 0x00U, 0xEFU, 0x00U};

    /* 1. T2 timeout (1250 ms) with no first DT aborts immediately (0 retries). */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;
    mockAdvanceMs(1250U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_TIMEOUT, txData[0][1]);
    txCount = 0;

    /* 2. T1 mid-window timeout sends BOTH retry CTS #1 and #2 before aborting. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    uint8_t dt1[8] = {1U, 10U, 11U, 12U, 13U, 14U, 15U, 16U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    mockAdvanceMs(750U); /* T1 -> retry CTS #1 for packet 2 */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(2U, txData[0][2]);
    txCount = 0;

    /* Duplicate DT1 (seq < rxNextPacket) is ignored; T2 -> retry CTS #2. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt1, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(1250U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(2U, txData[0][2]);
    txCount = 0;

    /* 3rd timeout (T2 after retry CTS #2) exceeds tpMaxRetries=2 -> Abort. */
    mockAdvanceMs(1250U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_TIMEOUT, txData[0][1]);
    txCount = 0;

    /* 3. Out-of-order DT2 (seq < windowEnd) refreshes T1 instead of aborting at T2. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;
    mockAdvanceMs(700U);
    uint8_t dt2[8] = {2U, 17U, 18U, 19U, 20U, 21U, 22U, 23U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, dt2, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    mockAdvanceMs(600U); /* 1300 ms > initial T2, but only 600 ms < T1 (750 ms) */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    mockAdvanceMs(150U); /* +750 ms since DT2 -> retry CTS #1 for packet 1 */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_CTS, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT8(1U, txData[0][2]);
}

static void testTpMaxPayload1785BytesAndPadding(void) {
    /* 1. Verify 0xFF padding on final packet of a 10-byte transfer. */
    uint8_t shortPayload[10];
    memset(shortPayload, 0x2AU, sizeof(shortPayload));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, shortPayload, 10U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    uint32_t ctsHdr = 0x1CEC56F4U;
    uint8_t cts2[8] = {J1939DL_TPCM_CTS, 2U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ctsHdr, cts2, 8U));
    txCount = 0;
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);
    TEST_ASSERT_EQUAL_HEX8(0x2AU, txData[1][3]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, txData[1][4]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, txData[1][5]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, txData[1][6]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, txData[1][7]);

    /* 2. Full 1785-byte (255-packet) RTS/CTS RX reassembly check. */
    uint8_t fullPayload[J1939DL_TP_MAX_DATA_LENGTH];
    for (uint16_t i = 0; i < J1939DL_TP_MAX_DATA_LENGTH; i++) {
        fullPayload[i] = (uint8_t)(i & 0xFFU);
    }
    uint32_t cmHdr = 0x1CEC56F4U;
    uint32_t dtHdr = 0x1CEB56F4U;
    uint8_t rtsMax[8] = {
        J1939DL_TPCM_RTS,
        (uint8_t)(J1939DL_TP_MAX_DATA_LENGTH & 0xFFU),
        (uint8_t)((J1939DL_TP_MAX_DATA_LENGTH >> 8) & 0xFFU),
        255U, 255U, 0x00U, 0xEFU, 0x00U
    };
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .tpDefaultCtsLimit = 255U,
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .rxCompleteCallback = mockOnRxTp,
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rtsMax, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    for (uint16_t seq = 1U; seq <= 255U; seq++) {
        uint8_t dt[8];
        dt[0] = (uint8_t)seq;
        memcpy(&dt[1], &fullPayload[(seq - 1U) * 7U], 7U);
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueRxFrame(&bus, &dtHdr, dt, 8U));
        j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    }
    TEST_ASSERT_EQUAL_UINT32(1U, tpRxCount);
    TEST_ASSERT_EQUAL_UINT16(J1939DL_TP_MAX_DATA_LENGTH, tpRxLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(fullPayload, tpRxData,
            J1939DL_TP_MAX_DATA_LENGTH);
}

static void testTpValidationAbortAndPrematureAck(void) {
    uint32_t cmHdr = 0x1CEC56F4U;
    uint32_t dtHdr = 0x1CEB56F4U;

    /* 1. Mismatched packetCount in RTS replies with ABORT_RESOURCES. */
    uint8_t badRts[8] = {J1939DL_TPCM_RTS, 18U, 0U, 4U, 4U, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, badRts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_RESOURCES, txData[0][1]);
    txCount = 0;

    /* 2. Full rtsPool rejects 5th peer with ABORT_OPEN_SESSION. */
    for (uint8_t peer = 1U; peer <= 4U; peer++) {
        uint32_t peerCm = J1939DL_HDR_SET(7U, 0U, 236U, 0x56U, peer);
        uint8_t rts[8] = {J1939DL_TPCM_RTS, 18U, 0U, 3U, 3U, 0x00U, 0xEFU, 0x00U};
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueRxFrame(&bus, &peerCm, rts, 8U));
    }
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;
    uint32_t peer5Cm = J1939DL_HDR_SET(7U, 0U, 236U, 0x56U, 5U);
    uint8_t rts5[8] = {J1939DL_TPCM_RTS, 18U, 0U, 3U, 3U, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &peer5Cm, rts5, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_OPEN_SESSION, txData[0][1]);

    /* 3. Responder receives remote Conn_Abort mid-transfer and ignores DT. */
    uint8_t abortPeer1[8] = {J1939DL_TPCM_ABORT, 2U, 0xFFU, 0xFFU, 0xFFU,
            0x00U, 0xEFU, 0x00U};
    uint32_t peer1Cm = J1939DL_HDR_SET(7U, 0U, 236U, 0x56U, 1U);
    uint32_t peer1Dt = J1939DL_HDR_SET(7U, 0U, 235U, 0x56U, 1U);
    uint8_t dt[8] = {1U, 1U, 2U, 3U, 4U, 5U, 6U, 7U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &peer1Cm, abortPeer1, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &peer1Dt, dt, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    /* 4. Originator ignores premature EOM_ACK and aborts on invalid CTS. */
    j1939DlReset(&bus);
    txCount = 0;
    uint8_t payload[18];
    memset(payload, 0x42U, sizeof(payload));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    uint8_t earlyAck[8] = {J1939DL_TPCM_EOM_ACK, 18U, 0U, 3U, 0xFFU,
            0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, earlyAck, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, tpTxServicedCount);

    uint8_t badCts[8] = {J1939DL_TPCM_CTS, 2U, 0U, 0xFFU, 0xFFU,
            0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, badCts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_RESOURCES, txData[0][1]);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_ABORTED, tpTxServicedResult);
    (void)dtHdr;
}

static void testTpSimultaneousTxRxSamePeerHwConfirm(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnTpTxServiced,
                .useHwTxConfirm = true,
            }));

    uint8_t payload[14];
    memset(payload, 0x55U, sizeof(payload));
    /* Start TX session to peer 0xF4 and confirm its RTS at t=0. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECF456U, true));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    /* Start RX session from the same peer 0xF4; confirm CTS at t=200ms. */
    uint32_t cmHdr = 0x1CEC56F4U;
    uint8_t rts[8] = {J1939DL_TPCM_RTS, 14U, 0U, 2U, 2U, 0x00U, 0xEEU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    txCount = 0;

    mockAdvanceMs(200U); /* t=200ms: RX CTS confirmed -> RX T2 expires at 1450ms */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECF456U, true));
    mockAdvanceMs(1050U); /* t=1250ms: TX T3 expires; RX T2 must NOT expire yet */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, tpTxServicedResult);
    txCount = 0;

    mockAdvanceMs(200U); /* t=1450ms: RX T2 expires and queues Conn_Abort */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_TIMEOUT, txData[0][1]);
}

static bool rejectRtsTx(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    (void)handle;
    (void)header;
    (void)data;
    (void)dlc;
    return false;
}

static void testRtsHwTxConfirmBurstAnchorsOnLastDt(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .rxCompleteCallback = mockOnRxTp,
                .txServicedCallback = mockOnTpTxServiced,
                .useHwTxConfirm = true,
            }));

    uint8_t payload[14];
    memset(payload, 0x66U, sizeof(payload));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CECF456U, true));

    /* CTS(2, 1) queues DT1 and DT2 into the burst at t=0. */
    uint32_t cmHdr = 0x1CEC56F4U;
    uint8_t cts[8] = {J1939DL_TPCM_CTS, 2U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, cts, 8U));
    txCount = 0;
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* DT1 */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE); /* DT2 */
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);

    /* Confirm DT1 at t=50ms, then DT2 at t=200ms -> T3 must expire at t=1450ms. */
    mockAdvanceMs(50U);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CEBF456U, true));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    mockAdvanceMs(150U); /* t=200ms */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x1CEBF456U, true));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    mockAdvanceMs(1100U); /* t=1300ms (50 + 1250): must NOT expire yet! */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, tpTxServicedCount);

    mockAdvanceMs(150U); /* t=1450ms (200 + 1250): T3 expires now! */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, tpTxServicedResult);
}

static void testTpInvalidRtsPgnAndBusOffTimeout(void) {
    /* 1. RX RTS with invalid packetedMessagePgn (0x00EF56 and EDP=1) -> Abort. */
    uint32_t cmHdr = 0x1CEC56F4U;
    uint8_t badPdu1Rts[8] = {
        J1939DL_TPCM_RTS, 14U, 0U, 2U, 2U, 0x56U, 0xEFU, 0x00U
    };
    uint8_t badEdpRts[8] = {
        J1939DL_TPCM_RTS, 14U, 0U, 2U, 2U, 0x00U, 0xEFU, 0x02U
    };
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, badPdu1Rts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_RESOURCES, txData[0][1]);
    TEST_ASSERT_EQUAL_HEX8(0x56U, txData[0][5]);

    txCount = 0;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, badEdpRts, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_ABORT, txData[0][0]);
    TEST_ASSERT_EQUAL_UINT8(J1939DL_ABORT_RESOURCES, txData[0][1]);

    /* 2. txQueue permanently full in RTS TX CONN_INIT times out cleanly. */
    mockSetTxHandler(rejectRtsTx);
    uint8_t dummy[1] = {0U};
    for (uint8_t i = 0U; i < J1939DL_TX_QUEUE_SIZE; i++) {
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00FF00U, J1939DL_GLOBAL_ADDRESS,
                6U, dummy, 1U));
    }
    uint8_t payload[14];
    memset(payload, 0x88U, sizeof(payload));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, tpTxServicedCount);

    mockAdvanceMs(1250U);
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, tpTxServicedResult);

    /* 3. txQueue permanently full during DATA_TRANSFER + CONN_CLOSURE frees slot. */
    j1939DlReset(&bus);
    mockSetTxHandler(captureTx);
    tpTxServicedCount = 0U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    uint8_t cts[8] = {J1939DL_TPCM_CTS, 2U, 1U, 0xFFU, 0xFFU, 0x00U, 0xEFU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, cts, 8U));
    (void)j1939DlProcessRx(&bus, J1939DL_RX_QUEUE_SIZE);

    /* Bus goes offline and txQueue fills completely before DT1 or Conn_Abort. */
    mockSetTxHandler(rejectRtsTx);
    for (uint8_t i = 0U; i < J1939DL_TX_QUEUE_SIZE; i++) {
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00FF00U, J1939DL_GLOBAL_ADDRESS,
                6U, dummy, 1U));
    }
    mockAdvanceMs(1250U); /* T3 in DATA_TRANSFER -> triggerRtsAbort arms Tr (200ms) */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, tpTxServicedCount);

    mockAdvanceMs(200U); /* Tr expires in CONN_CLOSURE -> closes without wedging! */
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, tpTxServicedCount);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_TIMEOUT, tpTxServicedResult);

    /* Verify session slot for peer 0xF4 is free again! */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EF00U, 0xF4U, 7U, payload,
            (uint16_t)sizeof(payload)));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testTpQueueRtsSendsCmRts);
    RUN_TEST(testTpTxRetransmitsOnCts);
    RUN_TEST(testTpRxRetriesOnGap);
    RUN_TEST(testTpTxT3NotCutByT4);
    RUN_TEST(testTpTimerRollover);
    RUN_TEST(testTpRtsRejectsMaxPacketsOne);
    RUN_TEST(testTpCtsZeroIgnoredBeforeEst);
    RUN_TEST(testTpStrayCtsAbortsTransfer);
    RUN_TEST(testTpCmIgnoresWrongDest);
    RUN_TEST(testTpQueuePdu2SpecificUsesRts);
    RUN_TEST(testTpDisabledOnCoreOnlyHandle);
    RUN_TEST(testTpTxServicedCallbacks);
    RUN_TEST(testRtsHwTxConfirmT3AnchorAndAbort);
    RUN_TEST(testTpMultiWindowFastCtsNoFalseAbort);
    RUN_TEST(testTpRxMidWindowGapWaitsForWindowEnd);
    RUN_TEST(testTpCtsZeroHoldAndT4Timeout);
    RUN_TEST(testTpDuplicateRtsSameAndDiffPgn);
    RUN_TEST(testTpRxT1T2TimeoutsAndRetryLimit);
    RUN_TEST(testTpMaxPayload1785BytesAndPadding);
    RUN_TEST(testTpValidationAbortAndPrematureAck);
    RUN_TEST(testTpSimultaneousTxRxSamePeerHwConfirm);
    RUN_TEST(testRtsHwTxConfirmBurstAnchorsOnLastDt);
    RUN_TEST(testTpInvalidRtsPgnAndBusOffTimeout);
    return UNITY_END();
}
