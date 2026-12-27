#ifndef MOCK_PLATFORM_H
#define MOCK_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>
#include "J1939DlTypes.h"

typedef bool (*MockPlatform_TxFn_t)(const J1939Dl_Handle_t* handle,
        uint32_t header, const uint8_t* data, uint8_t dlc);

/* Mock inspection helpers for unit tests */
void mockPlatformReset(void);
void mockSetTxHandler(MockPlatform_TxFn_t fn);
uint32_t mockCriticalDepth(void);
uint32_t mockCriticalEnterCount(void);
void mockSetTickMs(uint32_t ms);
void mockAdvanceMs(uint32_t ms);

#endif /* MOCK_PLATFORM_H */
