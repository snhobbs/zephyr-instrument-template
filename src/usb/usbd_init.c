/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Application USB device initialisation — new UDC/USBD stack.
 *
 * Registers all USB classes declared in the devicetree (CDC-ACM UARTs and,
 * on boards that enable it, CDC-ECM Ethernet) under a single FS configuration.
 * High-speed is added automatically on controllers that support it.
 *
 * Modelled after zephyr/samples/subsys/usb/common/sample_usbd_init.c —
 * refer to that file for annotated documentation of each API call.
 */

#include "usbd_init.h"

#include <zephyr/device.h>
#include <zephyr/usb/usbd.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(app_usbd, LOG_LEVEL_INF);

/* ── Device context ──────────────────────────────────────────────────────── */

USBD_DEVICE_DEFINE(app_usbd,
		   DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)),
		   CONFIG_APP_USB_VID, CONFIG_APP_USB_PID);

/* ── String descriptors ─────────────────────────────────────────────────── */

USBD_DESC_LANG_DEFINE(app_lang);
USBD_DESC_MANUFACTURER_DEFINE(app_mfr,     CONFIG_APP_USB_MANUFACTURER);
USBD_DESC_PRODUCT_DEFINE(app_product,      CONFIG_APP_USB_PRODUCT);
/* Serial number sourced from HWINFO (unique hardware identifier). */
IF_ENABLED(CONFIG_HWINFO, (USBD_DESC_SERIAL_NUMBER_DEFINE(app_sn)));

/* ── Configuration descriptors ──────────────────────────────────────────── */

USBD_DESC_CONFIG_DEFINE(app_fs_cfg_desc, "FS Configuration");
USBD_CONFIGURATION_DEFINE(app_fs_config,
			  USB_SCD_SELF_POWERED,
			  /* bMaxPower in 2 mA units — 125 × 2 = 250 mA */
			  125,
			  &app_fs_cfg_desc);

#if USBD_SUPPORTS_HIGH_SPEED
USBD_DESC_CONFIG_DEFINE(app_hs_cfg_desc, "HS Configuration");
USBD_CONFIGURATION_DEFINE(app_hs_config,
			  USB_SCD_SELF_POWERED,
			  125,
			  &app_hs_cfg_desc);
#endif

/* ── VBUS message callback ──────────────────────────────────────────────── */

static void app_usbd_msg_cb(struct usbd_context *const ctx,
			    const struct usbd_msg *msg)
{
	LOG_DBG("USBD message: %s", usbd_msg_type_string(msg->type));

	if (usbd_can_detect_vbus(ctx)) {
		if (msg->type == USBD_MSG_VBUS_READY) {
			if (usbd_enable(ctx)) {
				LOG_ERR("Failed to enable USB device");
			}
		}
		if (msg->type == USBD_MSG_VBUS_REMOVED) {
			if (usbd_disable(ctx)) {
				LOG_ERR("Failed to disable USB device");
			}
		}
	}
}

/* ── Helper: set IAD code triple for multi-interface CDC classes ─────────── */

static void fix_code_triple(struct usbd_context *ctx,
			     const enum usbd_speed speed)
{
	if (IS_ENABLED(CONFIG_USBD_CDC_ACM_CLASS) ||
	    IS_ENABLED(CONFIG_USBD_CDC_ECM_CLASS) ||
	    IS_ENABLED(CONFIG_USBD_CDC_NCM_CLASS)) {
		/* CDC class needs the IAD "Miscellaneous" code triple */
		usbd_device_set_code_triple(ctx, speed,
					    USB_BCC_MISCELLANEOUS, 0x02, 0x01);
	} else if (IS_ENABLED(CONFIG_USBD_TMC)) {
		/* USBTMC: bDeviceClass = 0x00 (defined at interface level) */
		usbd_device_set_code_triple(ctx, speed, 0, 0, 0);
	} else {
		usbd_device_set_code_triple(ctx, speed, 0, 0, 0);
	}
}

/* ── Public initialisation entry point ─────────────────────────────────── */

int app_usbd_init(void)
{
	int err;

	/* String descriptors */
	err = usbd_add_descriptor(&app_usbd, &app_lang);
	if (err) {
		LOG_ERR("Failed to add language descriptor (%d)", err);
		return err;
	}

	err = usbd_add_descriptor(&app_usbd, &app_mfr);
	if (err) {
		LOG_ERR("Failed to add manufacturer descriptor (%d)", err);
		return err;
	}

	err = usbd_add_descriptor(&app_usbd, &app_product);
	if (err) {
		LOG_ERR("Failed to add product descriptor (%d)", err);
		return err;
	}

	IF_ENABLED(CONFIG_HWINFO, (
		err = usbd_add_descriptor(&app_usbd, &app_sn);
	))
	if (err) {
		LOG_ERR("Failed to add serial-number descriptor (%d)", err);
		return err;
	}

	/* High-speed configuration (if the controller supports it) */
#if USBD_SUPPORTS_HIGH_SPEED
	if (usbd_caps_speed(&app_usbd) == USBD_SPEED_HS) {
		err = usbd_add_configuration(&app_usbd, USBD_SPEED_HS,
					     &app_hs_config);
		if (err) {
			LOG_ERR("Failed to add HS configuration (%d)", err);
			return err;
		}

		err = usbd_register_all_classes(&app_usbd, USBD_SPEED_HS, 1,
						NULL);
		if (err) {
			LOG_ERR("Failed to register HS classes (%d)", err);
			return err;
		}

		fix_code_triple(&app_usbd, USBD_SPEED_HS);
	}
#endif

	/* Full-speed configuration — always present */
	err = usbd_add_configuration(&app_usbd, USBD_SPEED_FS, &app_fs_config);
	if (err) {
		LOG_ERR("Failed to add FS configuration (%d)", err);
		return err;
	}

	err = usbd_register_all_classes(&app_usbd, USBD_SPEED_FS, 1, NULL);
	if (err) {
		LOG_ERR("Failed to register FS classes (%d)", err);
		return err;
	}

	fix_code_triple(&app_usbd, USBD_SPEED_FS);

	/* VBUS detection callback */
	err = usbd_msg_register_cb(&app_usbd, app_usbd_msg_cb);
	if (err) {
		LOG_ERR("Failed to register USB message callback (%d)", err);
		return err;
	}

	/* Initialise the device context */
	err = usbd_init(&app_usbd);
	if (err) {
		LOG_ERR("Failed to initialise USB device (%d)", err);
		return err;
	}

	/* Enable immediately unless the controller can detect VBUS — in that
	 * case the message callback will call usbd_enable() on VBUS_READY. */
	if (!usbd_can_detect_vbus(&app_usbd)) {
		err = usbd_enable(&app_usbd);
		if (err) {
			LOG_ERR("Failed to enable USB device (%d)", err);
			return err;
		}
	}

	LOG_INF("USB device initialised (VID=0x%04x PID=0x%04x)",
		CONFIG_APP_USB_VID, CONFIG_APP_USB_PID);
	return 0;
}
