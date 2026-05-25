#pragma once

/* scpi_serial.h — SCPI serial backend public API
 *
 * All implementation details (ring buffer, instance struct, macro) are
 * internal to scpi_serial.c.  This header exposes only the start function.
 *
 * Kconfig:  APP_SCPI_SERIAL
 * DT alias: scpi-serial  →  uart or cdc_acm_uart node
 */

#ifdef __cplusplus
extern "C" {
#endif

#if defined(CONFIG_APP_SCPI_SERIAL)
/** Start the SCPI serial backend thread. */
void start_scpi_serial(void);
#endif

#ifdef __cplusplus
}
#endif
