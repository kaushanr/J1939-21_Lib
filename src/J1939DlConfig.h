/**
 * @file J1939DlConfig.h
 * @brief Compile-time configuration and protocol limits for SAE J1939-21 (DEC2006).
 *
 * Override any @c \#ifndef parameter via compiler flags (e.g., @c -D...).
 * Bounds checks are enforced internally in @c J1939DlInternal.h at compile time.
 */

#ifndef J1939DL_CONFIG_H
#define J1939DL_CONFIG_H

/**
 * @defgroup j1939dl_config Compile-Time Configuration
 * @brief Sizing controls and SAE J1939-21 default parameters.
 * @{
 */

#ifndef J1939DL_TP_MAX_PACKETS
/**
 * @brief Maximum number of TP.DT packets per Transport Protocol message.
 *
 * Valid range: @c 2..255. Also determines @ref J1939DL_TP_MAX_DATA_LENGTH and
 * the static buffer size of each TP session object.
 */
#define J1939DL_TP_MAX_PACKETS          255U
#endif

/** @brief Payload bytes carried in each TP.DT data packet (fixed by SAE J1939-21). */
#define J1939DL_TP_PACKED_DATA_SIZE     7U

/** @brief Maximum multipacket payload length in bytes (@ref J1939DL_TP_MAX_PACKETS * 7). */
#define J1939DL_TP_MAX_DATA_LENGTH      (J1939DL_TP_MAX_PACKETS * J1939DL_TP_PACKED_DATA_SIZE)

#ifndef J1939DL_TX_QUEUE_SIZE
/**
 * @brief Static capacity of each instance's outgoing CAN frame queue.
 *
 * Valid range: @c 1..254 frames.
 */
#define J1939DL_TX_QUEUE_SIZE           16U
#endif

#ifndef J1939DL_RX_QUEUE_SIZE
/**
 * @brief Static capacity of each instance's incoming CAN frame ring buffer.
 *
 * Valid range: @c 1..255 frames.
 */
#define J1939DL_RX_QUEUE_SIZE           32U
#endif

#ifndef J1939DL_TP_MAX_RETRIES
/**
 * @brief Default maximum CTS retry count on missing TP.DT packets (SAE J1939-21 Section 5.12.3.b).
 *
 * Valid range: @c 0..255. Used when @c J1939Dl_Config_t::tpMaxRetries is @c 0.
 */
#define J1939DL_TP_MAX_RETRIES          2U
#endif

#ifndef J1939DL_TP_DEFAULT_CTS_LIMIT
/**
 * @brief Default maximum packets requested per CTS window (SAE J1939-21 Section 5.12.6).
 *
 * Valid range: @c 2..255. Used when @c J1939Dl_Config_t::tpDefaultCtsLimit is @c 0.
 */
#define J1939DL_TP_DEFAULT_CTS_LIMIT    16U
#endif

/** @} */

#endif /* J1939DL_CONFIG_H */
