#include "MockPlatform.h"
#include "J1939Platform.h"
#include <stddef.h>

static uint32_t criticalDepth = 0;
static uint32_t criticalEnterCount = 0;
static uint32_t mockNowMs = 0;
static MockPlatform_TxFn_t mockTxHandler = NULL;

void mockPlatformReset(void) {
    criticalDepth = 0;
    criticalEnterCount = 0;
    mockNowMs = 0;
    mockTxHandler = NULL;
}

void mockSetTxHandler(MockPlatform_TxFn_t fn) {
    mockTxHandler = fn;
}

uint32_t j1939PlatformEnterCritical(void) {
    uint32_t prev = criticalDepth;
    criticalDepth++;
    criticalEnterCount++;
    return prev;
}

void j1939PlatformExitCritical(uint32_t state) {
    criticalDepth = state;
}

uint32_t j1939PlatformGetTickMs(void) {
    return mockNowMs;
}

bool j1939PlatformTransmit(const J1939Dl_Handle_t* handle, uint32_t header,
        const uint8_t* data, uint8_t dlc) {
    if (mockTxHandler == NULL) {
        return false;
    }
    return mockTxHandler(handle, header, data, dlc);
}

void mockSetTickMs(uint32_t ms) {
    mockNowMs = ms;
}

void mockAdvanceMs(uint32_t ms) {
    mockNowMs += ms;
}

uint32_t mockCriticalDepth(void) {
    return criticalDepth;
}

uint32_t mockCriticalEnterCount(void) {
    return criticalEnterCount;
}
