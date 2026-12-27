#define _POSIX_C_SOURCE 200809L

#include "unity.h"
#include "J1939Dl.h"
#include "J1939Platform.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

/*----------------------------------------------------------------------------
 * POSIX pthread Platform Implementation (overrides weak defaults)
 *----------------------------------------------------------------------------*/

static pthread_mutex_t gCriticalMutex;
static pthread_mutex_t gLockA;
static pthread_mutex_t gLockB;
static pthread_mutex_t gFallbackLock;

static atomic_int gLockBalanceA;
static atomic_int gLockBalanceB;
static atomic_int gCriticalBalance;

static J1939Dl_Handle_t gNodeA;
static J1939Dl_Handle_t gNodeB;
static J1939Dl_TpRtsSession_t gRtsPoolA[4];
static J1939Dl_TpRtsSession_t gRtsPoolB[4];
static J1939Dl_TpBamSession_t gBamPoolA[2];
static J1939Dl_TpBamSession_t gBamPoolB[2];

static void initRecursiveMutex(pthread_mutex_t* mtx) {
    pthread_mutexattr_t attr;
    TEST_ASSERT_EQUAL_INT(0, pthread_mutexattr_init(&attr));
    TEST_ASSERT_EQUAL_INT(0,
            pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE));
    TEST_ASSERT_EQUAL_INT(0, pthread_mutex_init(mtx, &attr));
    TEST_ASSERT_EQUAL_INT(0, pthread_mutexattr_destroy(&attr));
}

uint32_t j1939PlatformEnterCritical(void) {
    pthread_mutex_lock(&gCriticalMutex);
    atomic_fetch_add(&gCriticalBalance, 1);
    return 0U;
}

void j1939PlatformExitCritical(uint32_t state) {
    (void)state;
    atomic_fetch_sub(&gCriticalBalance, 1);
    pthread_mutex_unlock(&gCriticalMutex);
}

void j1939PlatformLock(const J1939Dl_Handle_t* handle) {
    if (handle == &gNodeA) {
        pthread_mutex_lock(&gLockA);
        atomic_fetch_add(&gLockBalanceA, 1);
    } else if (handle == &gNodeB) {
        pthread_mutex_lock(&gLockB);
        atomic_fetch_add(&gLockBalanceB, 1);
    } else {
        pthread_mutex_lock(&gFallbackLock);
    }
}

void j1939PlatformUnlock(const J1939Dl_Handle_t* handle) {
    if (handle == &gNodeA) {
        atomic_fetch_sub(&gLockBalanceA, 1);
        pthread_mutex_unlock(&gLockA);
    } else if (handle == &gNodeB) {
        atomic_fetch_sub(&gLockBalanceB, 1);
        pthread_mutex_unlock(&gLockB);
    } else {
        pthread_mutex_unlock(&gFallbackLock);
    }
}

uint32_t j1939PlatformGetTickMs(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL +
            (uint64_t)ts.tv_nsec / 1000000ULL);
}

static atomic_bool gUseHwTxConfirm;

bool j1939PlatformTransmit(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    J1939Dl_Handle_t* peer = NULL;
    J1939Dl_Handle_t* self = NULL;
    if (handle == &gNodeA) {
        self = &gNodeA;
        peer = &gNodeB;
    } else if (handle == &gNodeB) {
        self = &gNodeB;
        peer = &gNodeA;
    } else {
        return false;
    }
    const bool accepted =
            j1939DlEnqueueRxFrame(peer, &header, data, dlc) == J1939DL_STATUS_OK;
    if (accepted && atomic_load(&gUseHwTxConfirm)) {
        J1939Dl_Status_t confirmStatus =
                j1939DlEnqueueTxConfirm(self, header, true);
        (void)confirmStatus;
    }
    return accepted;
}

static void sleepUs(uint32_t us) {
    struct timespec req;
    req.tv_sec = (time_t)(us / 1000000U);
    req.tv_nsec = (long)((us % 1000000U) * 1000U);
    nanosleep(&req, NULL);
}

/*----------------------------------------------------------------------------
 * Shared Test Context & Callbacks
 *----------------------------------------------------------------------------*/

typedef struct {
    J1939Dl_Handle_t* self;
    uint8_t peerAddr;
    atomic_uint rxTpCount;
    atomic_uint rxSingleCount;
    atomic_uint rxPayloadErrors;
    atomic_uint txTpOkCount;
    atomic_uint txSingleOkCount;
    atomic_uint txFailCount;
    atomic_bool chainOnTx;
    atomic_bool chainOnRx;
}NodeCtx_t;

static NodeCtx_t gCtxA;
static NodeCtx_t gCtxB;
static atomic_bool gStopThreads;

static void fillPattern(uint8_t* buf, uint16_t len, uint8_t seed) {
    for (uint16_t i = 0U; i < len; i++) {
        buf[i] = (uint8_t)(seed ^ (uint8_t)(i * 3U + 1U));
    }
}

static bool checkPattern(const uint8_t* buf, uint16_t len, uint8_t seed) {
    for (uint16_t i = 0U; i < len; i++) {
        if (buf[i] != (uint8_t)(seed ^ (uint8_t)(i * 3U + 1U))) {
            return false;
        }
    }
    return true;
}

static void onRxComplete(uint32_t pgn, uint8_t sourceAddr, uint8_t destAddr,
        const uint8_t* data, uint16_t dataLength, void* userCtx) {
    NodeCtx_t* ctx = (NodeCtx_t*)userCtx;
    (void)sourceAddr;
    (void)destAddr;

    if (pgn == 0x00EF00U && dataLength >= 9U) {
        if (dataLength != 100U || !checkPattern(data, dataLength, data[0] ^ 1U)) {
            atomic_fetch_add(&ctx->rxPayloadErrors, 1U);
        }
        atomic_fetch_add(&ctx->rxTpCount, 1U);

        bool expected = true;
        if (atomic_compare_exchange_strong(&ctx->chainOnRx, &expected, false)) {
            uint8_t reply[64];
            fillPattern(reply, (uint16_t)sizeof(reply), 0xC3U);
            while (j1939DlEnqueueTxMsg(ctx->self, 0x00EF00U, ctx->peerAddr,
                    7U, reply, (uint16_t)sizeof(reply)) != J1939DL_STATUS_OK) {
                sleepUs(200U);
            }
        }
    } else if (pgn == 0x00FF10U && dataLength == 4U) {
        atomic_fetch_add(&ctx->rxSingleCount, 1U);
    }
}

static void onTxServiced(uint32_t pgn, uint8_t destAddr,
        J1939Dl_TxResult_t result, void* userCtx) {
    NodeCtx_t* ctx = (NodeCtx_t*)userCtx;
    (void)destAddr;

    if (result != J1939DL_TX_OK) {
        atomic_fetch_add(&ctx->txFailCount, 1U);
        return;
    }

    if (pgn == 0x00EF00U) {
        atomic_fetch_add(&ctx->txTpOkCount, 1U);

        bool expected = true;
        if (atomic_compare_exchange_strong(&ctx->chainOnTx, &expected, false)) {
            uint8_t followUp[100];
            fillPattern(followUp, (uint16_t)sizeof(followUp), 0x5AU);
            while (j1939DlEnqueueTxMsg(ctx->self, 0x00EF00U, ctx->peerAddr,
                    7U, followUp, (uint16_t)sizeof(followUp)) !=
                    J1939DL_STATUS_OK) {
                sleepUs(200U);
            }
        }
    } else if (pgn == 0x00FF10U) {
        atomic_fetch_add(&ctx->txSingleOkCount, 1U);
    }
}

/*----------------------------------------------------------------------------
 * Separate RX / TP / TX Worker Threads per Node
 *----------------------------------------------------------------------------*/

static void* rxThreadFn(void* arg) {
    J1939Dl_Handle_t* handle = (J1939Dl_Handle_t*)arg;
    while (!atomic_load(&gStopThreads)) {
        (void)j1939DlProcessRx(handle, 8U);
        sleepUs(200U);
    }
    return NULL;
}

static void* tpThreadFn(void* arg) {
    J1939Dl_Handle_t* handle = (J1939Dl_Handle_t*)arg;
    while (!atomic_load(&gStopThreads)) {
        j1939DlProcessTp(handle);
        sleepUs(200U);
    }
    return NULL;
}

static void* txThreadFn(void* arg) {
    J1939Dl_Handle_t* handle = (J1939Dl_Handle_t*)arg;
    while (!atomic_load(&gStopThreads)) {
        (void)j1939DlProcessTx(handle, 8U);
        sleepUs(200U);
    }
    return NULL;
}

typedef struct {
    J1939Dl_Handle_t* handle;
    uint8_t peerAddr;
    uint32_t iterations;
    uint8_t seedBase;
}ProducerArgs_t;

static void* producerThreadFn(void* arg) {
    ProducerArgs_t* args = (ProducerArgs_t*)arg;
    uint8_t single[4] = {1U, 2U, 3U, 4U};
    uint8_t tp[40];

    for (uint32_t i = 0U; i < args->iterations; i++) {
        J1939Dl_Status_t status = j1939DlEnqueueTxMsg(args->handle, 0x00FF10U,
                J1939DL_GLOBAL_ADDRESS, 6U, single, (uint16_t)sizeof(single));
        (void)status;
        fillPattern(tp, (uint16_t)sizeof(tp),
                (uint8_t)(args->seedBase + (uint8_t)i));
        status = j1939DlEnqueueTxMsg(args->handle, 0x00EF00U, args->peerAddr,
                7U, tp, (uint16_t)sizeof(tp));
        (void)status;
        sleepUs(300U);
    }
    return NULL;
}

static void startThreeThreadNode(J1939Dl_Handle_t* handle, pthread_t threads[3]) {
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[0], NULL, rxThreadFn, handle));
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[1], NULL, tpThreadFn, handle));
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[2], NULL, txThreadFn, handle));
}

static void stopThreeThreadNode(pthread_t threads[3]) {
    for (int i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL_INT(0, pthread_join(threads[i], NULL));
    }
}

void setUp(void) {
    initRecursiveMutex(&gCriticalMutex);
    initRecursiveMutex(&gLockA);
    initRecursiveMutex(&gLockB);
    initRecursiveMutex(&gFallbackLock);

    atomic_init(&gLockBalanceA, 0);
    atomic_init(&gLockBalanceB, 0);
    atomic_init(&gCriticalBalance, 0);
    atomic_init(&gStopThreads, false);
    atomic_init(&gUseHwTxConfirm, false);

    memset(&gCtxA, 0, sizeof(gCtxA));
    memset(&gCtxB, 0, sizeof(gCtxB));
    gCtxA.self = &gNodeA;
    gCtxA.peerAddr = 0x20U;
    gCtxB.self = &gNodeB;
    gCtxB.peerAddr = 0x10U;

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&gNodeA, &(const J1939Dl_Config_t){
                .sourceAddress = 0x10U,
                .rtsPool = J1939DL_RTS_POOL(gRtsPoolA),
                .bamPool = J1939DL_BAM_POOL(gBamPoolA),
                .userCtx = &gCtxA,
                .rxCompleteCallback = onRxComplete,
                .txServicedCallback = onTxServiced,
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&gNodeB, &(const J1939Dl_Config_t){
                .sourceAddress = 0x20U,
                .rtsPool = J1939DL_RTS_POOL(gRtsPoolB),
                .bamPool = J1939DL_BAM_POOL(gBamPoolB),
                .userCtx = &gCtxB,
                .rxCompleteCallback = onRxComplete,
                .txServicedCallback = onTxServiced,
            }));
}

void tearDown(void) {
    pthread_mutex_destroy(&gCriticalMutex);
    pthread_mutex_destroy(&gLockA);
    pthread_mutex_destroy(&gLockB);
    pthread_mutex_destroy(&gFallbackLock);
}

/*----------------------------------------------------------------------------
 * Multithreaded Test Cases
 *----------------------------------------------------------------------------*/

static void testThreeThreadSplitRtsAndSingleFrames(void) {
    const uint32_t tpPerDir = 10U;
    const uint32_t singlePerDir = 20U;
    pthread_t threadsA[3];
    pthread_t threadsB[3];

    startThreeThreadNode(&gNodeA, threadsA);
    startThreeThreadNode(&gNodeB, threadsB);

    for (uint32_t i = 0U; i < tpPerDir; i++) {
        uint8_t payloadA[100];
        uint8_t payloadB[100];
        fillPattern(payloadA, (uint16_t)sizeof(payloadA), (uint8_t)(0x10U + i));
        fillPattern(payloadB, (uint16_t)sizeof(payloadB), (uint8_t)(0x80U + i));

        while (j1939DlEnqueueTxMsg(&gNodeA, 0x00EF00U, 0x20U, 7U,
                payloadA, (uint16_t)sizeof(payloadA)) != J1939DL_STATUS_OK) {
            sleepUs(500U);
        }
        while (j1939DlEnqueueTxMsg(&gNodeB, 0x00EF00U, 0x10U, 7U,
                payloadB, (uint16_t)sizeof(payloadB)) != J1939DL_STATUS_OK) {
            sleepUs(500U);
        }

        uint8_t sA[4] = {(uint8_t)i, 0xA1U, 0xA2U, 0xA3U};
        uint8_t sB[4] = {(uint8_t)i, 0xB1U, 0xB2U, 0xB3U};
        for (uint32_t s = 0U; s < singlePerDir / tpPerDir; s++) {
            while (j1939DlEnqueueTxMsg(&gNodeA, 0x00FF10U,
                    J1939DL_GLOBAL_ADDRESS, 6U, sA, 4U) != J1939DL_STATUS_OK) {
                sleepUs(200U);
            }
            while (j1939DlEnqueueTxMsg(&gNodeB, 0x00FF10U,
                    J1939DL_GLOBAL_ADDRESS, 6U, sB, 4U) != J1939DL_STATUS_OK) {
                sleepUs(200U);
            }
        }
    }

    const uint32_t startMs = j1939PlatformGetTickMs();
    while ((atomic_load(&gCtxA.rxTpCount) < tpPerDir ||
            atomic_load(&gCtxB.rxTpCount) < tpPerDir ||
            atomic_load(&gCtxA.rxSingleCount) < singlePerDir ||
            atomic_load(&gCtxB.rxSingleCount) < singlePerDir ||
            atomic_load(&gCtxA.txTpOkCount) < tpPerDir ||
            atomic_load(&gCtxB.txTpOkCount) < tpPerDir) &&
            (uint32_t)(j1939PlatformGetTickMs() - startMs) < 5000U) {
        sleepUs(1000U);
    }

    atomic_store(&gStopThreads, true);
    stopThreeThreadNode(threadsA);
    stopThreeThreadNode(threadsB);

    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxA.rxPayloadErrors));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxB.rxPayloadErrors));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxA.txFailCount));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxB.txFailCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxA.rxTpCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxB.rxTpCount));
    TEST_ASSERT_EQUAL_UINT32(singlePerDir, atomic_load(&gCtxA.rxSingleCount));
    TEST_ASSERT_EQUAL_UINT32(singlePerDir, atomic_load(&gCtxB.rxSingleCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxA.txTpOkCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxB.txTpOkCount));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gLockBalanceA));
    TEST_ASSERT_INT_WITHIN(0, 0, atomic_load(&gLockBalanceB));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gCriticalBalance));
}

static void testRecursiveLockChainedTpCallback(void) {
    pthread_t threadsA[3];
    pthread_t threadsB[3];

    atomic_store(&gCtxA.chainOnTx, true);
    atomic_store(&gCtxB.chainOnRx, true);

    startThreeThreadNode(&gNodeA, threadsA);
    startThreeThreadNode(&gNodeB, threadsB);

    uint8_t first[100];
    fillPattern(first, (uint16_t)sizeof(first), 0x33U);
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlEnqueueTxMsg(&gNodeA, 0x00EF00U, 0x20U, 7U,
            first, (uint16_t)sizeof(first)));

    const uint32_t startMs = j1939PlatformGetTickMs();
    while ((atomic_load(&gCtxA.txTpOkCount) < 2U ||
            atomic_load(&gCtxB.txTpOkCount) < 1U) &&
            (uint32_t)(j1939PlatformGetTickMs() - startMs) < 3000U) {
        sleepUs(1000U);
    }

    atomic_store(&gStopThreads, true);
    stopThreeThreadNode(threadsA);
    stopThreeThreadNode(threadsB);

    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxA.txFailCount));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxB.txFailCount));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxB.rxPayloadErrors));
    TEST_ASSERT_EQUAL_UINT32(2U, atomic_load(&gCtxA.txTpOkCount));
    TEST_ASSERT_EQUAL_UINT32(1U, atomic_load(&gCtxB.txTpOkCount));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gLockBalanceA));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gLockBalanceB));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gCriticalBalance));
}

static void testConcurrentProducersAndReset(void) {
    pthread_t threadsA[3];
    pthread_t threadsB[3];
    pthread_t producers[2];

    ProducerArgs_t prodA = {
        .handle = &gNodeA,
        .peerAddr = 0x20U,
        .iterations = 30U,
        .seedBase = 0x10U,
    };
    ProducerArgs_t prodB = {
        .handle = &gNodeB,
        .peerAddr = 0x10U,
        .iterations = 30U,
        .seedBase = 0x50U,
    };

    startThreeThreadNode(&gNodeA, threadsA);
    startThreeThreadNode(&gNodeB, threadsB);
    TEST_ASSERT_EQUAL_INT(0,
            pthread_create(&producers[0], NULL, producerThreadFn, &prodA));
    TEST_ASSERT_EQUAL_INT(0,
            pthread_create(&producers[1], NULL, producerThreadFn, &prodB));

    for (int i = 0; i < 4; i++) {
        sleepUs(3000U);
        j1939DlReset(&gNodeA);
    }

    TEST_ASSERT_EQUAL_INT(0, pthread_join(producers[0], NULL));
    TEST_ASSERT_EQUAL_INT(0, pthread_join(producers[1], NULL));
    atomic_store(&gStopThreads, true);
    stopThreeThreadNode(threadsA);
    stopThreeThreadNode(threadsB);

    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gLockBalanceA));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gLockBalanceB));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gCriticalBalance));
}

static void testThreeThreadSplitWithHwTxConfirm(void) {
    pthread_t threadsA[3];
    pthread_t threadsB[3];
    const uint32_t tpPerDir = 4U;
    const uint32_t singlePerDir = 20U;

    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&gNodeA, &(const J1939Dl_Config_t){
                .sourceAddress = 0x10U,
                .rtsPool = J1939DL_RTS_POOL(gRtsPoolA),
                .bamPool = J1939DL_BAM_POOL(gBamPoolA),
                .userCtx = &gCtxA,
                .rxCompleteCallback = onRxComplete,
                .txServicedCallback = onTxServiced,
                .useHwTxConfirm = true,
            }));
    TEST_ASSERT_EQUAL_INT(J1939DL_STATUS_OK,
            j1939DlInit(&gNodeB, &(const J1939Dl_Config_t){
                .sourceAddress = 0x20U,
                .rtsPool = J1939DL_RTS_POOL(gRtsPoolB),
                .bamPool = J1939DL_BAM_POOL(gBamPoolB),
                .userCtx = &gCtxB,
                .rxCompleteCallback = onRxComplete,
                .txServicedCallback = onTxServiced,
                .useHwTxConfirm = true,
            }));
    atomic_store(&gUseHwTxConfirm, true);

    startThreeThreadNode(&gNodeA, threadsA);
    startThreeThreadNode(&gNodeB, threadsB);

    uint8_t singlePayload[4] = {0xAAU, 0xBBU, 0xCCU, 0xDDU};
    for (uint32_t i = 0U; i < singlePerDir; i++) {
        while (j1939DlEnqueueTxMsg(&gNodeA, 0x00FF10U, J1939DL_GLOBAL_ADDRESS,
                3U, singlePayload, 4U) != J1939DL_STATUS_OK) {
            sleepUs(500U);
        }
        while (j1939DlEnqueueTxMsg(&gNodeB, 0x00FF10U, J1939DL_GLOBAL_ADDRESS,
                3U, singlePayload, 4U) != J1939DL_STATUS_OK) {
            sleepUs(500U);
        }
    }

    for (uint32_t i = 0U; i < tpPerDir; i++) {
        uint8_t payloadA[100];
        uint8_t payloadB[100];
        fillPattern(payloadA, (uint16_t)sizeof(payloadA), (uint8_t)(0x10U + i));
        fillPattern(payloadB, (uint16_t)sizeof(payloadB), (uint8_t)(0x40U + i));
        while (j1939DlEnqueueTxMsg(&gNodeA, 0x00EF00U, 0x20U, 7U,
                payloadA, (uint16_t)sizeof(payloadA)) != J1939DL_STATUS_OK) {
            sleepUs(1000U);
        }
        while (j1939DlEnqueueTxMsg(&gNodeB, 0x00EF00U, 0x10U, 7U,
                payloadB, (uint16_t)sizeof(payloadB)) != J1939DL_STATUS_OK) {
            sleepUs(1000U);
        }
    }

    const uint32_t startMs = j1939PlatformGetTickMs();
    while ((atomic_load(&gCtxA.rxTpCount) < tpPerDir ||
            atomic_load(&gCtxB.rxTpCount) < tpPerDir ||
            atomic_load(&gCtxA.rxSingleCount) < singlePerDir ||
            atomic_load(&gCtxB.rxSingleCount) < singlePerDir ||
            atomic_load(&gCtxA.txTpOkCount) < tpPerDir ||
            atomic_load(&gCtxB.txTpOkCount) < tpPerDir) &&
            (uint32_t)(j1939PlatformGetTickMs() - startMs) < 5000U) {
        sleepUs(1000U);
    }

    atomic_store(&gStopThreads, true);
    stopThreeThreadNode(threadsA);
    stopThreeThreadNode(threadsB);

    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxA.rxPayloadErrors));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxB.rxPayloadErrors));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxA.txFailCount));
    TEST_ASSERT_EQUAL_UINT32(0U, atomic_load(&gCtxB.txFailCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxA.rxTpCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxB.rxTpCount));
    TEST_ASSERT_EQUAL_UINT32(singlePerDir, atomic_load(&gCtxA.rxSingleCount));
    TEST_ASSERT_EQUAL_UINT32(singlePerDir, atomic_load(&gCtxB.rxSingleCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxA.txTpOkCount));
    TEST_ASSERT_EQUAL_UINT32(tpPerDir, atomic_load(&gCtxB.txTpOkCount));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gLockBalanceA));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gLockBalanceB));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&gCriticalBalance));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(testThreeThreadSplitRtsAndSingleFrames);
    RUN_TEST(testRecursiveLockChainedTpCallback);
    RUN_TEST(testConcurrentProducersAndReset);
    RUN_TEST(testThreeThreadSplitWithHwTxConfirm);
    return UNITY_END();
}
