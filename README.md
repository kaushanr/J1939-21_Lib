# J1939-21 Data Link Layer Library (`J1939-21_Lib`)

A portable **C11/C17** static-memory library implementing the **SAE J1939-21 (DEC2006)** Data Link Layer and Transport Protocol (RTS/CTS & BAM) for bare-metal MCUs, RTOS tasks, and Linux (SocketCAN).

- Compiles cleanly under **C11**, **C17**, and **C23** (`-Wall -Wextra -Wpedantic -Werror`).
- Includes `extern "C"` guards on public headers for **C++** integration.
- **Zero dynamic allocation** (`malloc`/`free`) and **zero mutable global state** — all state resides in caller-owned `J1939Dl_Handle_t` instances.

## Key Features

- **SAE J1939-21 (DEC2006) Core & TP:** PDU1/PDU2 29-bit framing, Request/ACK/NACK, Proprietary A/A2/B, and full multi-packet Transport Protocol (**RTS/CTS** and **BAM**, up to 1785 bytes).
- **Multi-Bus Support:** Pass independent `J1939Dl_Handle_t` instances for multiple CAN buses; route frames in `j1939PlatformTransmit()` by comparing `handle`.
- **O(1) Priority TX Queue:** 8-bin FIFO priority queue backed by a static free-node chain for deterministic real-time enqueue/dequeue.
- **Tunable Execution Budgets:** Pass `maxRxFrames` and `maxTxFrames` to `j1939DlProcess()`, `j1939DlProcessRx()`, and `j1939DlProcessTx()` for cooperative yielding and workload control.
- **Optional Hardware TX Confirmation (`useHwTxConfirm`):** Defer TX completion callbacks and TP inter-frame/timeout anchoring from mailbox submission to wire-ACK/abort via `j1939DlEnqueueTxConfirm()`.
- **Two-Tier Concurrency:** ISR-safe critical sections protect RX/TX/confirm rings; optional weak recursive mutex hooks (`j1939PlatformLock` / `j1939PlatformUnlock`) protect TP session pools across 2- and 3-thread/task splits.
- **Toolchain Portability (`J1939Compiler.h`):** Centralized, `#ifndef`-overridable hooks supporting GCC, Clang, TI C2000 (`CHAR_BIT == 16`), and custom compilers without modifying `src/`.
- **Semantic Versioning:** Compile-time macros (`J1939DL_VERSION`, `J1939DL_VERSION_STR`, `J1939DL_SPEC_YEAR`) and runtime accessors (`j1939DlGetVersion()`, `j1939DlGetVersionString()`) to detect header-versus-archive mismatches.

## Repository Layout

```text
J1939-21_Lib/
├── Makefile                    # Top-level build, install, and verification targets
├── src/
│   ├── J1939Dl.h               # Public API & version macros
│   ├── J1939DlTypes.h          # Public types, handle, config, and pool macros
│   ├── J1939DlConfig.h         # Compile-time queue sizes, limits, and defaults
│   ├── J1939Platform.h         # Link-time BSP/platform hook contract
│   ├── J1939Compiler.h         # Overridable compiler/target portability macros
│   ├── J1939DlInternal.h       # Private internal header (requires -DJ1939DL_INTERNAL_BUILD)
│   ├── J1939DlCore.c           # Init, reset, address accessors, version, weak defaults
│   ├── J1939DlQueue.c          # RX/TX/confirm rings and O(1) priority TX bins
│   ├── J1939DlPdu.c            # PDU1/PDU2 framing, filtering, Request/ACK/Proprietary
│   ├── J1939DlTpRts.c          # RTS/CTS Transport Protocol state machine
│   ├── J1939DlTpBam.c          # BAM Transport Protocol state machine
│   └── Makefile                # Static archive (libj1939dl.a) & install rules
├── tests/
│   ├── TestPdu.c               # PDU, framing, control frames, and version tests
│   ├── TestQueue.c             # Queue, priority bin, budget, and HW confirm tests
│   ├── TestTpRts.c             # RTS/CTS compliance and timing tests
│   ├── TestTpBam.c             # BAM compliance and timing tests
│   ├── TestConcurrency.c       # Multithreaded pthread 3-thread split & reset tests
│   ├── mocks/                  # Reusable platform/BSP mocks
│   ├── unity/                  # Unity C test framework
│   └── Makefile                # Test, sanitizer, analyzer, coverage, clang, lint targets
└── docs/
    ├── J1939-21_DataLink_Presentation.pdf
    └── J1939-21_DataLink_Presentation.odp
```

## Architecture & Layer Boundaries

```text
Application Layer (ECU app, GB/T 27930, custom)
   |  j1939DlEnqueueTxMsg() / j1939DlSet*()       ^  rxCompleteCallback()
   |  (main-loop / task / thread context)         |  txServicedCallback()
   v                                              |
+----------------------------------------------------------------------+
|                      J1939-21 Library (libj1939dl.a)                 |
|   Core  |  O(1) TX / RX / Confirm Queues  |  PDU  |  TP (RTS / BAM)  |
+----------------------------------------------------------------------+
   |  j1939PlatformTransmit()    [calls DOWN]     ^  j1939DlEnqueueRxFrame()
   |  j1939PlatformGetTickMs()                    |  j1939DlEnqueueTxConfirm()
   |  j1939PlatformEnter/ExitCritical()           |  [BSP ISR / thread calls UP]
   |  j1939PlatformLock/Unlock() (optional)       |
   v                                              |
Platform BSP / CAN Driver (STM32 HAL, TI C2000, AURIX, SPI-CAN, SocketCAN)
```

## Platform Hooks (`src/J1939Platform.h`)

| Hook | Required | ISR-Safe | Purpose |
| :--- | :---: | :---: | :--- |
| `j1939PlatformEnterCritical(void)` | Yes | Yes | Save & mask interrupts/lock for ring buffer protection |
| `j1939PlatformExitCritical(uint32_t state)` | Yes | Yes | Restore previous interrupt/lock state (nest-safe) |
| `j1939PlatformGetTickMs(void)` | Yes | Yes | Monotonic 32-bit millisecond counter (wraps mod 2³²) |
| `j1939PlatformTransmit(handle, hdr, data, dlc)` | Yes | No | Non-blocking CAN TX mailbox submit (`true` if accepted) |
| `j1939PlatformLock(handle)` | No (weak no-op) | No | Recursive per-handle mutex for multi-threaded TP pools |
| `j1939PlatformUnlock(handle)` | No (weak no-op) | No | Release per-handle recursive mutex |
| `j1939AssertionFailed(file, line)` | No (weak halt) | — | Override handler for failed `J1939DL_ASSERT` checks |

## Quick Start

```c
#include "J1939Dl.h"

static J1939Dl_Handle_t       gDl;
static J1939Dl_TpRtsSession_t gRtsPool[2];
static J1939Dl_TpBamSession_t gBamPool[1];

static void onRxComplete(uint32_t pgn, uint8_t sa, uint8_t da,
        const uint8_t* data, uint16_t len, void* userCtx) {
    (void)pgn; (void)sa; (void)da; (void)data; (void)len; (void)userCtx;
    /* Handle single-frame PDUs and reassembled TP messages in task context. */
}

static void onTxServiced(uint32_t pgn, uint8_t da,
        J1939Dl_TxResult_t result, void* userCtx) {
    (void)pgn; (void)da; (void)result; (void)userCtx;
    /* Track completion or retry/error status. */
}

void appInit(void) {
    const J1939Dl_Config_t cfg = {
        .sourceAddress      = 0x80U,
        .rtsPool            = J1939DL_RTS_POOL(gRtsPool),
        .bamPool            = J1939DL_BAM_POOL(gBamPool),
        .rxCompleteCallback = onRxComplete,
        .txServicedCallback = onTxServiced,
        .useHwTxConfirm     = false, /* Set true if CAN driver reports TX ACK/abort */
    };

    if (j1939DlInit(&gDl, &cfg) != J1939DL_STATUS_OK) {
        /* Handle invalid configuration */
    }
}

void appStep(void) {
    /* Process RX, TP timers/state machines, and TX within bounded frame budgets. */
    j1939DlProcess(&gDl, J1939DL_RX_QUEUE_SIZE, J1939DL_TX_QUEUE_SIZE);
}
```

> Most enqueue and init APIs are marked `J1939DL_NODISCARD` (`warn_unused_result`) so dropped frames or invalid states are not silently ignored.

## Building & Installing

### Make (Linux / Cross-Compile)

```bash
make                                         # Release static archive -> build/libj1939dl.a
make debug                                   # Debug archive with J1939DL_ASSERT enabled
make install PREFIX=/path/to/sysroot         # Installs 5 public headers + libj1939dl.a

# Example ARM Cortex-M cross-compile
make CC=arm-none-eabi-gcc AR=arm-none-eabi-ar ARFLAGS=rcs release
```

### Direct Source Drop-In (STM32CubeIDE, TI CCS, IAR, etc.)

Add `src/*.c` to your project, add `src/` to your include path, and define `-DJ1939DL_INTERNAL_BUILD` when compiling the library's `.c` files. Application code only includes the public headers (`J1939Dl.h`, `J1939Platform.h`, etc.) and never defines `J1939DL_INTERNAL_BUILD`.

## Verification & Test Suite

The test suite uses Unity and runs on Linux/WSL:

| Command | Description |
| :--- | :--- |
| `make test` | Build Debug library and run all unit & concurrency tests |
| `make test-asan` | AddressSanitizer + UndefinedBehaviorSanitizer (`ASan`/`UBSan`) |
| `make test-tsan` | ThreadSanitizer (`TSan`) on multithreaded tests |
| `make test-analyze` | GCC static analyzer (`-fanalyzer`) |
| `make test-coverage` | Line/branch coverage via `gcov`, `gcovr`, and `lcov` |
| `make test-clang` | Rebuild and run all tests with Clang |
| `make test-lint` | `cppcheck` and `clang-tidy` static checks |
| `make verify STRICT_TOOLS=1` | Run all 7 stages above and fail on missing tools |

## Configuration & Versioning

- **Compile-time sizing:** Queue depths (`J1939DL_RX_QUEUE_SIZE`, `J1939DL_TX_QUEUE_SIZE`), retry limits, and default CTS limits live in [src/J1939DlConfig.h](src/J1939DlConfig.h).
- **Compiler overrides:** Any macro in [src/J1939Compiler.h](src/J1939Compiler.h) can be overridden via `-D...` or `--preinclude`/`-include`.
- **Version checks:**
  ```c
  #if !defined(J1939DL_VERSION) || (J1939DL_VERSION < J1939DL_VERSION_ENCODE(1, 0, 0))
  #error "Requires J1939-21_Lib >= 1.0.0"
  #endif
  /* Startup check when linking prebuilt libj1939dl.a: */
  assert(j1939DlGetVersion() == J1939DL_VERSION);
  ```

## Documentation

Full architecture diagrams, timing comparisons, locking rationale, test setup instructions, and a step-by-step STM32F4 superloop bring-up guide are available in:
- [docs/J1939-21_DataLink_Presentation.pdf](docs/J1939-21_DataLink_Presentation.pdf)
- [docs/J1939-21_DataLink_Presentation.odp](docs/J1939-21_DataLink_Presentation.odp)

## License & Disclaimer

- This library is released under the [MIT License](LICENSE).
- The bundled Unity test framework in `tests/unity/` is licensed under the MIT License (see [tests/unity/LICENSE.txt](tests/unity/LICENSE.txt)).
- This is an independent implementation of the SAE J1939-21 (DEC2006) Data Link Layer protocol. It is not affiliated with, endorsed by, or certified by SAE International.
- The software is provided "AS IS", without warranty of any kind and without functional-safety certification (e.g., ISO 26262 or formal MISRA C certification). Users are responsible for validating suitability for their target system.
