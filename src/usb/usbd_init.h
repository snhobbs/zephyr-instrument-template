/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Application USB device initialisation — new UDC/USBD stack
 * (CONFIG_USB_DEVICE_STACK_NEXT).
 *
 * Call app_usbd_init() from main() before starting any service that depends
 * on a USB CDC-ACM UART (console, shell, SCPI serial).  The function
 * initialises and enables the USB device; on VBUS-capable controllers it
 * also registers a message callback that enables/disables the device
 * automatically when the cable is inserted/removed.
 */

#ifndef APP_USBD_INIT_H
#define APP_USBD_INIT_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialise and enable the USB device (new USBD stack).
 *
 * @return 0 on success, negative errno on failure.
 */
int app_usbd_init(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_USBD_INIT_H */
