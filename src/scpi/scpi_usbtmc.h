/* scpi_usbtmc.h — SCPI USB TMC backend public API
 *
 * Exposes SCPI over USB using the USB Test and Measurement Class (USBTMC)
 * with the USB488 subclass.  Host-side support:
 *
 *   Linux  : python-usbtmc, linux-usbtmc kernel driver (/dev/usbtmc0)
 *   Windows: NI-VISA (GPIB-USB-HS compatible), Keysight Connection Expert
 *   macOS  : NI-VISA
 *
 * Kconfig: CONFIG_APP_SCPI_USBTMC
 * Requires: CONFIG_USB_DEVICE_STACK_NEXT, CONFIG_USBD_TMC
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#if defined(CONFIG_APP_SCPI_USBTMC)
/** Start the SCPI USB TMC backend thread. */
void start_scpi_usbtmc(void);
#endif

#ifdef __cplusplus
}
#endif
