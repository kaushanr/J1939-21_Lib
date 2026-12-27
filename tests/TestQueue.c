#include "unity.h"
#include "J1939Dl.h"
#include "MockPlatform.h"
#include <string.h>

static J1939Dl_Handle_t bus;

static uint32_t txCount = 0;
static uint32_t txHeaders[8] = {0};
static uint32_t txLastHeader = 0;
static uint8_t txLastData[8] = {0};
static uint32_t txLastDlc = 0;
static const J1939Dl_Handle_t* txLastHandle = NULL;
static uint32_t mailboxFreeSlots = 0;

static uint32_t rxFrameCount = 0;
static uint32_t rxLastPgn = 0;
static uint8_t rxLastSa = 0;
static uint16_t rxLastLen = 0;
static uint8_t rxLastData[8] = {0};
static void* rxLastCtx = NULL;

static uint32_t txServicedCount = 0;
static uint32_t txServicedPgn = 0;
static uint8_t txServicedDa = 0;
static J1939Dl_TxResult_t txServicedResult = J1939DL_TX_ABORTED;
static void* txServicedCtx = NULL;
static bool txServicedChainFrame = false;

static const J1939Dl_Handle_t* routeBusA = NULL;
static const J1939Dl_Handle_t* routeBusB = NULL;
static uint32_t busATxCount = 0;
static uint32_t busBTxCount = 0;
static uint32_t busALastHeader = 0;
static uint32_t busBLastHeader = 0;
static bool busABusy = false;

static bool mockTxRouteTwoBuses(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    (void)data;
    (void)dlc;
    if (handle == routeBusA) {
        if (busABusy) {
            return false;
        }
        busATxCount++;
        busALastHeader = header;
        return true;
    }
    if (handle == routeBusB) {
        busBTxCount++;
        busBLastHeader = header;
        return true;
    }
    return false;
}

static void mockOnTxFrameServiced(uint32_t pgn, uint8_t destAddr,
        J1939Dl_TxResult_t result, void* userCtx) {
    txServicedCount++;
    txServicedPgn = pgn;
    txServicedDa = destAddr;
    txServicedResult = result;
    txServicedCtx = userCtx;
    if (txServicedChainFrame) {
        txServicedChainFrame = false;
        uint8_t dummy[1] = {0};
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00FF02U, J1939DL_GLOBAL_ADDRESS,
                6U, dummy, 1U));
    }
}

static bool mockTxAccept(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    if (txCount < 8U) {
        txHeaders[txCount] = header;
    }
    txCount++;
    txLastHeader = header;
    txLastDlc = dlc;
    txLastHandle = handle;
    memset(txLastData, 0, sizeof(txLastData));
    memcpy(txLastData, data, dlc);
    return true;
}

static bool mockTxReentrant(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    (void)mockTxAccept(handle, header, data, dlc);
    (void)j1939DlProcessTx(&bus, 1U);
    return true;
}

static bool mockTxLimited(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    if (mailboxFreeSlots == 0U) {
        return false;
    }
    mailboxFreeSlots--;
    return mockTxAccept(handle, header, data, dlc);
}

static void mockOnRxFrame(uint32_t pgn, uint8_t sourceAddr,
        uint8_t destAddr, const uint8_t* data, uint16_t dataLength,
        void* userCtx) {
    (void)destAddr;
    rxFrameCount++;
    rxLastPgn = pgn;
    rxLastSa = sourceAddr;
    rxLastLen = dataLength;
    rxLastCtx = userCtx;
    if (data != NULL && dataLength <= sizeof(rxLastData)) {
        memcpy(rxLastData, data, dataLength);
    }
}

static void burstInjectOnRx(uint32_t pgn, uint8_t sourceAddr,
        uint8_t destAddr, const uint8_t* data, uint16_t dataLength,
        void* userCtx) {
    mockOnRxFrame(pgn, sourceAddr, destAddr, data, dataLength, userCtx);
    uint32_t isrHdr = 0x18FF09F4U;
    uint8_t isrData[1] = {0x99U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &isrHdr, isrData, 1U));
}

void setUp(void) {
    mockPlatformReset();
    mockSetTxHandler(mockTxAccept);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rxCompleteCallback = mockOnRxFrame,
            }));

    txCount = 0;
    memset(txHeaders, 0, sizeof(txHeaders));
    txLastHeader = 0;
    txLastDlc = 0;
    txLastHandle = NULL;
    mailboxFreeSlots = 0;
    memset(txLastData, 0, sizeof(txLastData));

    rxFrameCount = 0;
    rxLastPgn = 0;
    rxLastSa = 0;
    rxLastLen = 0;
    rxLastCtx = NULL;
    memset(rxLastData, 0, sizeof(rxLastData));

    txServicedCount = 0;
    txServicedPgn = 0;
    txServicedDa = 0;
    txServicedResult = J1939DL_TX_ABORTED;
    txServicedCtx = NULL;
    txServicedChainFrame = false;

    routeBusA = NULL;
    routeBusB = NULL;
    busATxCount = 0;
    busBTxCount = 0;
    busALastHeader = 0;
    busBLastHeader = 0;
    busABusy = false;
}

void tearDown(void) {
    TEST_ASSERT_EQUAL_UINT32(0U, mockCriticalDepth());
}

static void testSourceAddressAccess(void) {
    TEST_ASSERT_EQUAL_HEX8(0x56U, j1939DlGetSourceAddress(&bus));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetSourceAddress(&bus, 0x21U));
    TEST_ASSERT_EQUAL_HEX8(0x21U, j1939DlGetSourceAddress(&bus));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetSourceAddress(&bus, J1939DL_GLOBAL_ADDRESS));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetSourceAddress(NULL, 0x21U));
    TEST_ASSERT_EQUAL_HEX8(0x21U, j1939DlGetSourceAddress(&bus));
}

static bool mockTxResetAndReenqueue(const J1939Dl_Handle_t* handle,
        uint32_t header, const uint8_t* data, uint8_t dlc) {
    (void)mockTxAccept(handle, header, data, dlc);
    j1939DlReset(&bus);
    uint8_t nextData[1] = {0x55U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF02U, J1939DL_GLOBAL_ADDRESS, 6U,
            nextData, 1U));
    return true;
}

static void testInitValidationAndReset(void) {
    J1939Dl_Handle_t tmp;
    J1939Dl_TpRtsSession_t rts[2];

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlInit(NULL, &(const J1939Dl_Config_t){.sourceAddress = 1U}));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlInit(&tmp, &(const J1939Dl_Config_t){.sourceAddress = 255U}));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlInit(&tmp, &(const J1939Dl_Config_t){
                .sourceAddress = 1U,
                .tpDefaultCtsLimit = 1U,
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlInit(&tmp, &(const J1939Dl_Config_t){
                .sourceAddress = 1U,
                .rtsPool = {.sessions = NULL, .count = 2U},
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlInit(&tmp, &(const J1939Dl_Config_t){
                .sourceAddress = 1U,
                .rtsPool = {.sessions = rts, .count = 0U},
            }));

    /* j1939DlReset clears queued frames while preserving node address. */
    uint8_t reqPayload[3] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EA00U, J1939DL_GLOBAL_ADDRESS, 6U,
            reqPayload, 3U));
    j1939DlReset(&bus);
    TEST_ASSERT_EQUAL_HEX8(0x56U, j1939DlGetSourceAddress(&bus));
    (void)j1939DlProcessTx(&bus, 1U);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    /* Mid-transmit reset preserves nextTicket so post-reset frame is not lost. */
    mockSetTxHandler(mockTxResetAndReenqueue);
    txCount = 0U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS, 6U,
            reqPayload, 1U));
    TEST_ASSERT_EQUAL_UINT8(1U, j1939DlProcessTx(&bus, 1U));
    mockSetTxHandler(mockTxAccept);
    TEST_ASSERT_EQUAL_UINT8(1U, j1939DlProcessTx(&bus, 1U));
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x18FF0256U, txLastHeader);

    /* Sniffing-only behavior via platform TX hook returning false. */
    mockSetTxHandler(NULL);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&tmp, &(const J1939Dl_Config_t){
                .sourceAddress = 1U,
                .rxCompleteCallback = mockOnRxFrame,
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&tmp, 0x00EA00U, J1939DL_GLOBAL_ADDRESS, 6U,
            reqPayload, 3U));
    TEST_ASSERT_EQUAL_UINT8(0U, j1939DlProcessTx(&tmp, 1U));
}

static void testQueueAndTransmitCan(void) {
    uint8_t payload[3] = {0x00U, 0xEEU, 0x00U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueTxMsg(&bus, 0x00EA00U, J1939DL_GLOBAL_ADDRESS, 8U,
            payload, 3U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueTxMsg(&bus, 0x00EA01U, J1939DL_GLOBAL_ADDRESS, 6U,
            payload, 3U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, 0xF4U, 6U, payload, 3U));

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EA00U, J1939DL_GLOBAL_ADDRESS, 6U,
            payload, 3U));

    (void)j1939DlProcessTx(&bus, 1U);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x18EAFF56U, txLastHeader);
    TEST_ASSERT_EQUAL_UINT32(3U, txLastDlc);
    TEST_ASSERT_EQUAL_HEX8(0xEEU, txLastData[1]);
}

static void testTxPriorityAndTpFifoOrder(void) {
    uint8_t data[8] = {0};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EC00U, 0xF4U, 7U, data, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EB00U, 0xF4U, 7U, data, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FFF4U, J1939DL_GLOBAL_ADDRESS, 3U,
            data, 8U));

    (void)j1939DlProcessTx(&bus, 1U);
    (void)j1939DlProcessTx(&bus, 1U);
    (void)j1939DlProcessTx(&bus, 1U);

    TEST_ASSERT_EQUAL_UINT32(3U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x0CFFF456U, txHeaders[0]);
    TEST_ASSERT_EQUAL_HEX32(0x1CECF456U, txHeaders[1]);
    TEST_ASSERT_EQUAL_HEX32(0x1CEBF456U, txHeaders[2]);
}

static void testTransmitReentrancyGuarded(void) {
    mockSetTxHandler(mockTxReentrant);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rxCompleteCallback = mockOnRxFrame,
            }));
    uint8_t payload[3] = {0};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EA00U, J1939DL_GLOBAL_ADDRESS, 6U,
            payload, 3U));
    (void)j1939DlProcessTx(&bus, 1U);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);

    (void)j1939DlProcessTx(&bus, 1U);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
}

static void testRxInvalidAndQueueFull(void) {
    uint32_t hdr = 0x18FF0156U;
    uint8_t data[8] = {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueRxFrame(&bus, NULL, data, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueRxFrame(&bus, &hdr, data, 9U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueRxFrame(&bus, &hdr, NULL, 1U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &hdr, NULL, 0U));
    j1939DlReset(&bus);

    for (uint32_t i = 0U; i < J1939DL_RX_QUEUE_SIZE; i++) {
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueRxFrame(&bus, &hdr, data, 8U));
    }
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_QUEUE_FULL,
            j1939DlEnqueueRxFrame(&bus, &hdr, data, 8U));

    J1939Dl_Diagnostics_t diag = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK, j1939DlGetDiagnostics(&bus, &diag));
    TEST_ASSERT_EQUAL_UINT32(1U, diag.rxQueueFullCount);

    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(J1939DL_RX_QUEUE_SIZE, rxFrameCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF01U, rxLastPgn);
    TEST_ASSERT_EQUAL_HEX8(0x56U, rxLastSa);
    TEST_ASSERT_EQUAL_UINT16(8U, rxLastLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, rxLastData, 8);
}

static void testProcessRxBudgeted(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rxCompleteCallback = burstInjectOnRx,
            }));

    uint32_t hdr = 0x18FF01F4U;
    uint8_t data[2] = {1U, 2U};
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueRxFrame(&bus, &hdr, data, 2U));
    }

    TEST_ASSERT_EQUAL_UINT8(2U, j1939DlProcessRx(&bus, 2U));
    TEST_ASSERT_EQUAL_UINT32(2U, rxFrameCount);

    bus.rxCompleteCallback = mockOnRxFrame;
    TEST_ASSERT_EQUAL_UINT8(4U, j1939DlProcessRx(&bus, 4U));
    TEST_ASSERT_EQUAL_UINT32(6U, rxFrameCount);
}

static void testProcessDrivesRegisteredTx(void) {
    mockSetTxHandler(mockTxLimited);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rxCompleteCallback = mockOnRxFrame,
            }));

    uint8_t payload[2] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS, 6U,
            payload, 2U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS, 6U,
            payload, 2U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS, 6U,
            payload, 2U));

    mailboxFreeSlots = 2U;
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);

    mailboxFreeSlots = 1U;
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(3U, txCount);
}

static void testMultiBusIsolation(void) {
    J1939Dl_Handle_t busA;
    J1939Dl_Handle_t busB;
    uint32_t ctxA = 1U;
    uint32_t ctxB = 2U;

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&busA, &(const J1939Dl_Config_t){
                .sourceAddress = 0x10U,
                .userCtx = &ctxA,
                .rxCompleteCallback = mockOnRxFrame,
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&busB, &(const J1939Dl_Config_t){
                .sourceAddress = 0x20U,
                .userCtx = &ctxB,
                .rxCompleteCallback = mockOnRxFrame,
            }));

    /* Frame addressed to 0x20 arrives on both buses: only busB accepts it! */
    uint32_t hdrToB = 0x18EF20F4U;
    uint8_t data[2] = {0xAAU, 0xBBU};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&busA, &hdrToB, data, 2U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&busB, &hdrToB, data, 2U));

    j1939DlProcess(&busA, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, rxFrameCount);

    j1939DlProcess(&busB, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, rxFrameCount);
    TEST_ASSERT_EQUAL_PTR(&ctxB, rxLastCtx);

    /* TX on busA carries busA's SA (0x10) and passes &busA to platform TX. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetRequest(&busA, 0xF4U, 0x00FEEBU));
    j1939DlProcess(&busA, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x18EAF410U, txLastHeader);
    TEST_ASSERT_EQUAL_PTR(&busA, txLastHandle);
}

static void testTxFrameServicedCallback(void) {
    uint8_t ctx = 0x42U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .userCtx = &ctx,
                .txServicedCallback = mockOnTxFrameServiced,
            }));

    /* Internal TP.CM and TP.DT frames must not fire txServicedCallback. */
    uint8_t tpDummy[8] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EC00U, 0xF4U, 7U, tpDummy, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EB00U, 0xF4U, 7U, tpDummy, 8U));
    (void)j1939DlProcessTx(&bus, 2U);
    TEST_ASSERT_EQUAL_UINT32(0U, txServicedCount);

    /* Non-TP PDU1 frame fires callback and allows chaining another frame. */
    uint8_t reqData[3] = {0};
    txServicedChainFrame = true;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EA00U, 0xF4U, 6U, reqData, 3U));
    (void)j1939DlProcessTx(&bus, 1U);
    TEST_ASSERT_EQUAL_UINT32(1U, txServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00EA00U, txServicedPgn);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, txServicedDa);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_OK, txServicedResult);
    TEST_ASSERT_EQUAL_PTR(&ctx, txServicedCtx);

    /* Chained PDU2 frame reports global destination address. */
    (void)j1939DlProcessTx(&bus, 1U);
    TEST_ASSERT_EQUAL_UINT32(2U, txServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF02U, txServicedPgn);
    TEST_ASSERT_EQUAL_HEX8(J1939DL_GLOBAL_ADDRESS, txServicedDa);
}

static void testMultiBusPlatformTransmit(void) {
    J1939Dl_Handle_t busA;
    J1939Dl_Handle_t busB;
    uint32_t ctxA = 1U;
    uint32_t ctxB = 2U;

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&busA, &(const J1939Dl_Config_t){
                .sourceAddress = 0x10U,
                .userCtx = &ctxA,
                .txServicedCallback = mockOnTxFrameServiced,
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&busB, &(const J1939Dl_Config_t){
                .sourceAddress = 0x20U,
                .userCtx = &ctxB,
                .txServicedCallback = mockOnTxFrameServiced,
            }));

    routeBusA = &busA;
    routeBusB = &busB;
    busABusy = true;
    mockSetTxHandler(mockTxRouteTwoBuses);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetRequest(&busA, 0xF4U, 0x00FEEBU));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetRequest(&busB, 0xF9U, 0x00FECAU));

    /* busA hardware mailbox is busy: frame stays queued on busA. */
    j1939DlProcess(&busA, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, busATxCount);
    TEST_ASSERT_EQUAL_UINT32(0U, txServicedCount);

    /* busB still transmits through the shared hook and reports ctxB. */
    j1939DlProcess(&busB, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, busBTxCount);
    TEST_ASSERT_EQUAL_HEX32(0x18EAF920U, busBLastHeader);
    TEST_ASSERT_EQUAL_UINT32(1U, txServicedCount);
    TEST_ASSERT_EQUAL_PTR(&ctxB, txServicedCtx);
    TEST_ASSERT_EQUAL_HEX32(0x00EA00U, txServicedPgn);
    TEST_ASSERT_EQUAL_HEX8(0xF9U, txServicedDa);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_OK, txServicedResult);

    /* Once busA frees up, it drains its queued frame and reports ctxA. */
    busABusy = false;
    j1939DlProcess(&busA, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, busATxCount);
    TEST_ASSERT_EQUAL_HEX32(0x18EAF410U, busALastHeader);
    TEST_ASSERT_EQUAL_UINT32(1U, busBTxCount);
    TEST_ASSERT_EQUAL_UINT32(2U, txServicedCount);
    TEST_ASSERT_EQUAL_PTR(&ctxA, txServicedCtx);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, txServicedDa);
}

static bool txPreemptInject = false;

static bool mockTxPreempt(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    (void)handle;
    (void)header;
    (void)data;
    (void)dlc;
    txLastHeader = header;
    txCount++;
    if (txPreemptInject) {
        txPreemptInject = false;
        uint8_t urgentData[1] = {0xAAU};
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00FF01U, J1939DL_GLOBAL_ADDRESS,
                1U, urgentData, 1U));
    }
    return true;
}

static void testTxPriorityBinsRecycleAndIsrPreempt(void) {
    uint32_t seqHeaders[J1939DL_TX_QUEUE_SIZE];
    uint8_t seqCount = 0U;

    /* Fill all slots across priorities 7..0 and verify queue-full diagnostic. */
    for (uint8_t i = 0U; i < J1939DL_TX_QUEUE_SIZE; i++) {
        const uint8_t prio = (uint8_t)(7U - (i % 8U));
        uint8_t data[1] = {i};
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00FF00U | i,
                J1939DL_GLOBAL_ADDRESS, prio, data, 1U));
    }
    uint8_t overflowData[1] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_QUEUE_FULL,
            j1939DlEnqueueTxMsg(&bus, 0x00FFFEU, J1939DL_GLOBAL_ADDRESS, 0U,
            overflowData, 1U));

    J1939Dl_Diagnostics_t diag = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK, j1939DlGetDiagnostics(&bus, &diag));
    TEST_ASSERT_EQUAL_UINT32(1U, diag.txQueueFullCount);

    /* Drain all frames: must be strictly non-decreasing priority and FIFO per bin. */
    uint8_t prevPrio = 0U;
    uint8_t prevIdxForPrio[8] = {0};
    bool seenPrio[8] = {false};
    for (uint8_t i = 0U; i < J1939DL_TX_QUEUE_SIZE; i++) {
        TEST_ASSERT_EQUAL_UINT8(1U, j1939DlProcessTx(&bus, 1U));
        seqHeaders[seqCount++] = txLastHeader;
        const uint8_t prio = J1939DL_HDR_GET_PRIO(txLastHeader);
        const uint8_t idx = txLastData[0];
        TEST_ASSERT_TRUE(prio >= prevPrio);
        if (seenPrio[prio]) {
            TEST_ASSERT_TRUE(idx > prevIdxForPrio[prio]);
        }
        seenPrio[prio] = true;
        prevIdxForPrio[prio] = idx;
        prevPrio = prio;
    }
    TEST_ASSERT_EQUAL_UINT8(0U, j1939DlProcessTx(&bus, 1U));
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TX_QUEUE_SIZE, seqCount);

    /* Refill and drain again to confirm free-list node recycling has no leaks. */
    for (uint8_t i = 0U; i < J1939DL_TX_QUEUE_SIZE; i++) {
        uint8_t data[1] = {i};
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxMsg(&bus, 0x00FF00U | i,
                J1939DL_GLOBAL_ADDRESS, 6U, data, 1U));
    }
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TX_QUEUE_SIZE,
            j1939DlProcessTx(&bus, J1939DL_TX_QUEUE_SIZE));

    /* Mid-transmit ISR insert of priority 1 leaves priority 6 removal intact. */
    txCount = 0U;
    txPreemptInject = true;
    mockSetTxHandler(mockTxPreempt);
    uint8_t lowData[1] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00FF02U, J1939DL_GLOBAL_ADDRESS, 6U,
            lowData, 1U));

    TEST_ASSERT_EQUAL_UINT8(1U, j1939DlProcessTx(&bus, 1U));
    TEST_ASSERT_EQUAL_HEX32(J1939DL_HDR_SET(6U, 0U, 0xFFU, 0x02U, 0x56U),
            txLastHeader);
    TEST_ASSERT_EQUAL_UINT8(1U, j1939DlProcessTx(&bus, 1U));
    TEST_ASSERT_EQUAL_HEX32(J1939DL_HDR_SET(1U, 0U, 0xFFU, 0x01U, 0x56U),
            txLastHeader);
    TEST_ASSERT_EQUAL_UINT8(0U, j1939DlProcessTx(&bus, 1U));
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);
    (void)seqHeaders;
}

static void testHwTxConfirmSingleFrame(void) {
    /* Disabled by default: returns J1939DL_STATUS_NOT_READY. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_NOT_READY,
            j1939DlEnqueueTxConfirm(&bus, 0x18EAF456U, true));

    uint8_t ctx = 0x77U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .userCtx = &ctx,
                .txServicedCallback = mockOnTxFrameServiced,
                .useHwTxConfirm = true,
            }));

    uint8_t req[3] = {0x00U, 0xEEU, 0x00U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&bus, 0x00EA00U, 0xF4U, 6U, req, 3U));
    TEST_ASSERT_EQUAL_UINT8(1U, j1939DlProcessTx(&bus, 1U));
    /* Callback must NOT fire until hardware confirmation arrives. */
    TEST_ASSERT_EQUAL_UINT32(0U, txServicedCount);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x18EAF456U, true));
    j1939DlProcessTp(&bus);
    TEST_ASSERT_EQUAL_UINT32(1U, txServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00EA00U, txServicedPgn);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, txServicedDa);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_OK, txServicedResult);
    TEST_ASSERT_EQUAL_PTR(&ctx, txServicedCtx);

    /* Hardware abort/failure reports J1939DL_TX_ABORTED. */
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x18FF0256U, false));
    j1939DlProcessTp(&bus);
    TEST_ASSERT_EQUAL_UINT32(2U, txServicedCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF02U, txServicedPgn);
    TEST_ASSERT_EQUAL_HEX8(J1939DL_GLOBAL_ADDRESS, txServicedDa);
    TEST_ASSERT_EQUAL_INT(J1939DL_TX_ABORTED, txServicedResult);

    /* Confirm ring reports QUEUE_FULL at capacity and recovers when drained. */
    for (uint32_t i = 0U; i < J1939DL_TX_QUEUE_SIZE; i++) {
        TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
                j1939DlEnqueueTxConfirm(&bus, 0x18EAF456U, true));
    }
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_QUEUE_FULL,
            j1939DlEnqueueTxConfirm(&bus, 0x18EAF456U, true));
    j1939DlProcessTp(&bus);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxConfirm(&bus, 0x18EAF456U, true));
    j1939DlProcessTp(&bus);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testSourceAddressAccess);
    RUN_TEST(testInitValidationAndReset);
    RUN_TEST(testQueueAndTransmitCan);
    RUN_TEST(testTxPriorityAndTpFifoOrder);
    RUN_TEST(testTransmitReentrancyGuarded);
    RUN_TEST(testRxInvalidAndQueueFull);
    RUN_TEST(testProcessRxBudgeted);
    RUN_TEST(testProcessDrivesRegisteredTx);
    RUN_TEST(testMultiBusIsolation);
    RUN_TEST(testTxFrameServicedCallback);
    RUN_TEST(testMultiBusPlatformTransmit);
    RUN_TEST(testTxPriorityBinsRecycleAndIsrPreempt);
    RUN_TEST(testHwTxConfirmSingleFrame);
    return UNITY_END();
}
