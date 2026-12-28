#include "unity.h"
#include "J1939Dl.h"
#include "MockPlatform.h"
#include <string.h>

static J1939Dl_Handle_t bus;
static J1939Dl_TpRtsSession_t rtsPool[2];
static J1939Dl_TpBamSession_t bamPool[2];

static uint32_t txCount = 0;
static uint32_t txLastHeader = 0;
static uint8_t txLastData[8] = {0};
static uint32_t txLastDlc = 0;

static uint32_t rxFrameCount = 0;
static uint32_t rxLastPgn = 0;
static uint8_t rxLastSa = 0;
static uint8_t rxLastDa = 0;
static uint16_t rxLastLen = 0;
static uint8_t rxLastData[8] = {0};

static bool mockTxAccept(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    (void)handle;
    txCount++;
    txLastHeader = header;
    txLastDlc = dlc;
    memcpy(txLastData, data, 8);
    return true;
}

static void mockOnRxFrame(uint32_t pgn, uint8_t sourceAddr,
        uint8_t destAddr, const uint8_t* data, uint16_t dataLength,
        void* userCtx) {
    (void)userCtx;
    rxFrameCount++;
    rxLastPgn = pgn;
    rxLastSa = sourceAddr;
    rxLastDa = destAddr;
    rxLastLen = dataLength;
    if (data != NULL && dataLength <= sizeof(rxLastData)) {
        memcpy(rxLastData, data, dataLength);
    }
}

void setUp(void) {
    mockPlatformReset();
    mockSetTxHandler(mockTxAccept);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&bus, &(const J1939Dl_Config_t){
                .sourceAddress = 0x56U,
                .rtsPool = J1939DL_RTS_POOL(rtsPool),
                .bamPool = J1939DL_BAM_POOL(bamPool),
                .rxCompleteCallback = mockOnRxFrame,
            }));

    txCount = 0;
    txLastHeader = 0;
    txLastDlc = 0;
    memset(txLastData, 0, sizeof(txLastData));

    rxFrameCount = 0;
    rxLastPgn = 0;
    rxLastSa = 0;
    rxLastDa = 0;
    rxLastLen = 0;
    memset(rxLastData, 0, sizeof(rxLastData));
}

void tearDown(void) {
    TEST_ASSERT_EQUAL_UINT32(0U, mockCriticalDepth());
}

static void testPgnFromHeader(void) {
    TEST_ASSERT_EQUAL_HEX32(0x00EA00U, j1939DlPgnFromHeader(0x18EA56F4U));
    TEST_ASSERT_EQUAL_HEX32(0x00FF01U, j1939DlPgnFromHeader(0x18FF0156U));
    TEST_ASSERT_EQUAL_HEX32(0x01EF00U, j1939DlPgnFromHeader(0x19EF5600U));
}

static void testPdu1FiltersWrongDest(void) {
    uint8_t data[8] = {0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U, 0x88U};

    uint32_t otherHdr = 0x18EF99F4U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &otherHdr, data, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, rxFrameCount);

    uint32_t localHdr = 0x18EF56F4U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &localHdr, data, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, rxFrameCount);
    TEST_ASSERT_EQUAL_HEX8(0x56U, rxLastDa);

    uint32_t globalHdr = 0x18EFFFF4U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &globalHdr, data, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, rxFrameCount);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, rxLastDa);
}

static void testShortFrameDelivered(void) {
    uint32_t hdr = 0x18FF02F4U;
    uint8_t data[3] = {0xAAU, 0xBBU, 0xCCU};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &hdr, data, 3U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, rxFrameCount);
    TEST_ASSERT_EQUAL_HEX32(0x00FF02U, rxLastPgn);
    TEST_ASSERT_EQUAL_HEX8(J1939DL_GLOBAL_ADDRESS, rxLastDa);
    TEST_ASSERT_EQUAL_UINT16(3U, rxLastLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, rxLastData, 3);
}

static void testRequestForwardedWithContext(void) {
    uint32_t hdr = 0x18EA56F4U;
    uint8_t data[3] = {0xEBU, 0xFEU, 0x00U};

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &hdr, data, 3U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);

    TEST_ASSERT_EQUAL_UINT32(1U, rxFrameCount);
    TEST_ASSERT_EQUAL_HEX32(J1939DL_PGN_REQUEST, rxLastPgn);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, rxLastSa);
    TEST_ASSERT_EQUAL_HEX8(0x56U, rxLastDa);
    TEST_ASSERT_EQUAL_UINT16(3U, rxLastLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(data, rxLastData, 3);
}

static void testSendRequestAndNack(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetRequest(&bus, 0xF4U, 0x00FEEBU));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x18EAF456U, txLastHeader);
    TEST_ASSERT_EQUAL_UINT32(3U, txLastDlc);
    TEST_ASSERT_EQUAL_HEX8(0xEBU, txLastData[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFEU, txLastData[1]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, txLastData[2]);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetAck1(&bus, 0xFFU, 0xF4U, 0x00FEEBU));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x18E8FF56U, txLastHeader);
    TEST_ASSERT_EQUAL_UINT8(1U, txLastData[0]);
    TEST_ASSERT_EQUAL_HEX8(0xF4U, txLastData[4]);
}

static void testSendProprietarySingleAndTp(void) {
    uint8_t shortPayload[4] = {1U, 2U, 3U, 4U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetProprietaryA(&bus, 0xF4U, shortPayload, 4U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, txCount);
    TEST_ASSERT_EQUAL_HEX32(0x18EFF456U, txLastHeader);
    TEST_ASSERT_EQUAL_UINT32(4U, txLastDlc);

    uint8_t longPayload[12] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetProprietaryB(&bus, 0x10U, longPayload, 12U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(2U, txCount);
    TEST_ASSERT_EQUAL_HEX32(J1939DL_PGN_TP_CM, j1939DlPgnFromHeader(txLastHeader));
    TEST_ASSERT_EQUAL_UINT8(J1939DL_TPCM_BAM, txLastData[0]);
}

static void testEdpNonZeroRejectedOnRx(void) {
    uint8_t data[8] = {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};
    uint32_t edp1Dp0 = 0x1AEF56F4U; /* EDP=1, DP=0 (reserved) */
    uint32_t edp1Dp1 = 0x1BEF56F4U; /* EDP=1, DP=1 (ISO 15765-3) */

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &edp1Dp0, data, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &edp1Dp1, data, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, rxFrameCount);
}

static void testAckVariantsAndProprietaryA2(void) {
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetAck0(&bus, 0x05U, 0xF4U, 0x00EF00U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT8(0U, txLastData[0]);
    TEST_ASSERT_EQUAL_HEX8(0x05U, txLastData[1]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, txLastData[2]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, txLastData[3]);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetAck2(&bus, 0xFFU, 0xF4U, 0x00EF00U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT8(2U, txLastData[0]);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetAck3(&bus, 0xFFU, 0xF4U, 0x00EF00U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT8(3U, txLastData[0]);

    uint8_t payload[4] = {0x11U, 0x22U, 0x33U, 0x44U};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlSetProprietaryA2(&bus, 0xF4U, payload, 4U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_HEX32(0x19EFF456U, txLastHeader);
    TEST_ASSERT_EQUAL_UINT32(4U, txLastDlc);

    uint8_t tpPayload[12] = {0};
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetRequest(&bus, 0xF4U, 0x020000U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetRequest(&bus, 0xF4U, 0x00EF56U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetAck0(&bus, 0xFFU, 0xF4U, 0x020000U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetAck0(&bus, 0xFFU, 0xF4U, 0x00EF56U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueTxMsg(&bus, 0x020000U, 0xF4U, 6U, payload, 4U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueTxMsg(&bus, 0x00EF56U, 0xF4U, 6U, payload, 4U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlEnqueueTxMsg(&bus, 0x00EF56U, 0xF4U, 7U, tpPayload, 12U));
}

static void testRxAckAndShortControlFrames(void) {
    uint8_t ackData[8] = {0U, 0xFFU, 0xFFU, 0xFFU, 0x56U, 0x00U, 0xEFU, 0x00U};
    uint32_t ackHdr = 0x18E8FFF4U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ackHdr, ackData, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, rxFrameCount);
    TEST_ASSERT_EQUAL_HEX32(J1939DL_PGN_ACKNOWLEDGMENT, rxLastPgn);
    TEST_ASSERT_EQUAL_HEX8(J1939DL_GLOBAL_ADDRESS, rxLastDa);

    /* Short control frames must be silently ignored. */
    uint32_t reqHdr = 0x18EA56F4U;
    uint32_t cmHdr = 0x1CEC56F4U;
    uint32_t dtHdr = 0x1CEB56F4U;
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &ackHdr, ackData, 7U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &reqHdr, ackData, 2U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &cmHdr, ackData, 7U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &dtHdr, ackData, 7U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(1U, rxFrameCount);
}

static void testRxGlobalSourceAndAckGlobalAddrRejected(void) {
    uint8_t data[8] = {J1939DL_TPCM_RTS, 14U, 0U, 2U, 2U, 0x00U, 0xEFU, 0x00U};
    uint32_t pdu2FromGlobal = 0x18FF01FFU;
    uint32_t pdu1FromGlobal = 0x18EF56FFU;
    uint32_t rtsFromGlobal = 0x1CEC56FFU;

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &pdu2FromGlobal, data, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &pdu1FromGlobal, data, 8U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueRxFrame(&bus, &rtsFromGlobal, data, 8U));
    j1939DlProcess(&bus, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
    TEST_ASSERT_EQUAL_UINT32(0U, rxFrameCount);
    TEST_ASSERT_EQUAL_UINT32(0U, txCount);

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetAck0(&bus, 0xFFU, J1939DL_GLOBAL_ADDRESS, 0x00EF00U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetAck1(&bus, 0xFFU, J1939DL_GLOBAL_ADDRESS, 0x00EF00U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetAck2(&bus, 0xFFU, J1939DL_GLOBAL_ADDRESS, 0x00EF00U));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_INVALID_ARGUMENT,
            j1939DlSetAck3(&bus, 0xFFU, J1939DL_GLOBAL_ADDRESS, 0x00EF00U));
}

static void testLibraryVersionMacrosAndAccessors(void) {
#if !defined(J1939DL_VERSION) || (J1939DL_VERSION < J1939DL_VERSION_ENCODE(1, 0, 0))
#error "J1939DL_VERSION preprocessor check failed"
#endif
    TEST_ASSERT_EQUAL_UINT32(J1939DL_VERSION, j1939DlGetVersion());
    TEST_ASSERT_EQUAL_UINT32(
            J1939DL_VERSION_ENCODE(J1939DL_VERSION_MAJOR,
                    J1939DL_VERSION_MINOR, J1939DL_VERSION_PATCH),
            J1939DL_VERSION);
    TEST_ASSERT_EQUAL_UINT32(2006U, J1939DL_SPEC_YEAR);
    TEST_ASSERT_EQUAL_STRING(J1939DL_VERSION_STR, j1939DlGetVersionString());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testPgnFromHeader);
    RUN_TEST(testPdu1FiltersWrongDest);
    RUN_TEST(testShortFrameDelivered);
    RUN_TEST(testRequestForwardedWithContext);
    RUN_TEST(testSendRequestAndNack);
    RUN_TEST(testSendProprietarySingleAndTp);
    RUN_TEST(testEdpNonZeroRejectedOnRx);
    RUN_TEST(testAckVariantsAndProprietaryA2);
    RUN_TEST(testRxAckAndShortControlFrames);
    RUN_TEST(testRxGlobalSourceAndAckGlobalAddrRejected);
    RUN_TEST(testLibraryVersionMacrosAndAccessors);
    return UNITY_END();
}
