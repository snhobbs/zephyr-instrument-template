/*
 * scpi_usbtmc.c — SCPI USB TMC backend
 *
 * Bridges the USBTMC class driver (src/usb/usbd_tmc.c) and the libscpi
 * command processor.
 *
 * Protocol flow:
 *
 *   1. Host writes a SCPI command via a DEV_DEP_MSG_OUT bulk transfer.
 *      usbd_tmc_rx_cb() is invoked with the payload bytes.
 *
 *   2. Payload bytes are pushed into a ring buffer; the processing
 *      semaphore is given.
 *
 *   3. The SCPI processing thread drains the ring buffer into SCPI_Input().
 *      libscpi builds the response by calling the write callback, which
 *      appends bytes to a response buffer.
 *
 *   4. After SCPI_Input() returns, if a response was produced, the thread
 *      calls usbd_tmc_write() to send it.  usbd_tmc_write() waits for the
 *      host to issue a REQUEST_DEV_DEP_MSG_IN and then performs the Bulk-IN
 *      transfer.
 *
 * Architecture mirrors scpi_serial.c — one thread, ring buffer + semaphore
 * for the RX path, a flat response buffer for the TX path.
 *
 * Kconfig: CONFIG_APP_SCPI_USBTMC
 */

#include "scpi_usbtmc.h"
#include "scpi_commands.h"
#include "../usb/usbd_tmc.h"

#include <scpi/scpi.h>
#include <zephyr/app_version.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(scpi_usbtmc, LOG_LEVEL_INF);

/* ── Sizing constants ────────────────────────────────────────────────────── */

#define USBTMC_SCPI_RX_BUF_SIZE   1024U
#define USBTMC_SCPI_TX_BUF_SIZE   1024U
#define USBTMC_SCPI_INPUT_BUF_LEN  256U
#define USBTMC_SCPI_ERR_QUEUE_LEN    8U
#define USBTMC_SCPI_STACK_SIZE      2048U

/* How long usbd_tmc_write() waits for a REQUEST_DEV_DEP_MSG_IN.
 * Instruments may sit idle between write and read; 10 s is generous. */
#define USBTMC_REQ_TIMEOUT_MS  10000

/* ── Static resources ────────────────────────────────────────────────────── */

RING_BUF_DECLARE(usbtmc_rx_rb, USBTMC_SCPI_RX_BUF_SIZE);
static K_SEM_DEFINE(usbtmc_rx_sem, 0, 1);

/* TX response buffer — populated by the libscpi write callback */
static uint8_t usbtmc_tx_buf[USBTMC_SCPI_TX_BUF_SIZE];
static size_t  usbtmc_tx_len;

static scpi_t scpi_ctx;
static char scpi_input_buf[USBTMC_SCPI_INPUT_BUF_LEN];
static scpi_error_t scpi_err_queue[USBTMC_SCPI_ERR_QUEUE_LEN];

/* ── SCPI interface callbacks ────────────────────────────────────────────── */

static size_t usbtmc_scpi_write(scpi_t *ctx, const char *data, size_t len)
{
	ARG_UNUSED(ctx);

	/* Append to the TX buffer; truncate silently if full. */
	size_t space = USBTMC_SCPI_TX_BUF_SIZE - usbtmc_tx_len;
	size_t copy  = MIN(len, space);

	if (copy < len) {
		LOG_WRN("scpi_usbtmc: TX buffer full, %zu bytes dropped",
			len - copy);
	}

	memcpy(&usbtmc_tx_buf[usbtmc_tx_len], data, copy);
	usbtmc_tx_len += copy;
	return len;  /* report full len consumed even if truncated */
}

static int usbtmc_scpi_error(scpi_t *ctx, int_fast16_t err)
{
	char buf[64];
	int n = snprintf(buf, sizeof(buf), "SCPI Error: %d\r\n", (int)err);

	if (n > 0) {
		(void)usbtmc_scpi_write(ctx, buf, (size_t)n);
	}
	return SCPI_RES_OK;
}

static scpi_result_t usbtmc_scpi_control(scpi_t *ctx, scpi_ctrl_name_t ctrl,
					 scpi_reg_val_t val)
{
	char buf[64];
	int n;

	if (ctrl == SCPI_CTRL_SRQ) {
		n = snprintf(buf, sizeof(buf), "**SRQ: 0x%X\r\n", val);
	} else {
		n = snprintf(buf, sizeof(buf), "**CTRL %02x: 0x%X\r\n",
			     ctrl, val);
	}
	if (n > 0) {
		(void)usbtmc_scpi_write(ctx, buf, (size_t)n);
	}
	return SCPI_RES_OK;
}

static scpi_result_t usbtmc_scpi_flush(scpi_t *ctx)
{
	ARG_UNUSED(ctx);
	return SCPI_RES_OK;
}

static scpi_result_t usbtmc_scpi_reset(scpi_t *ctx)
{
	ARG_UNUSED(ctx);
	return SCPI_RES_OK;
}

static const scpi_interface_t scpi_iface = {
	.error   = usbtmc_scpi_error,
	.write   = usbtmc_scpi_write,
	.control = usbtmc_scpi_control,
	.flush   = usbtmc_scpi_flush,
	.reset   = usbtmc_scpi_reset,
};

/* ── TMC RX callback (called by usbd_tmc.c request handler) ─────────────── */

static void usbtmc_rx_cb(const uint8_t *data, size_t len, bool eom, void *ctx)
{
	ARG_UNUSED(eom);
	ARG_UNUSED(ctx);

	ring_buf_put(&usbtmc_rx_rb, data, (uint32_t)len);
	k_sem_give(&usbtmc_rx_sem);
}

/* ── Processing thread ───────────────────────────────────────────────────── */

K_THREAD_STACK_DEFINE(usbtmc_stack, USBTMC_SCPI_STACK_SIZE);
static struct k_thread usbtmc_thread;

static void usbtmc_thread_fn(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	SCPI_Init(&scpi_ctx, g_scpi_commands_table,
		  (scpi_interface_t *)&scpi_iface,
		  scpi_units_def, COMPANY, BOARD_IDENTITY,
		  APP_VERSION_EXTENDED_STRING, "",
		  scpi_input_buf, ARRAY_SIZE(scpi_input_buf),
		  scpi_err_queue, ARRAY_SIZE(scpi_err_queue));

	/* NOTE: usbd_tmc_set_rx_cb() is called in start_scpi_usbtmc() before
	 * this thread is created, so the callback is already registered here. */

	LOG_INF("SCPI USB TMC backend started");

	uint8_t buf[64];
	uint32_t n;

	while (true) {
		/* Wait for incoming data */
		(void)k_sem_take(&usbtmc_rx_sem, K_FOREVER);

		/* Reset the TX accumulation buffer before processing */
		usbtmc_tx_len = 0;

		/* Drain the ring buffer into libscpi */
		while ((n = ring_buf_get(&usbtmc_rx_rb, buf, sizeof(buf))) > 0) {
			SCPI_Input(&scpi_ctx, (char *)buf, (int)n);
		}

		/* If libscpi produced a response, send it via USB TMC. */
		if (usbtmc_tx_len > 0) {
			int ret = usbd_tmc_write(usbtmc_tx_buf, usbtmc_tx_len,
						 true,
						 K_MSEC(USBTMC_REQ_TIMEOUT_MS));
			if (ret != 0) {
				LOG_WRN("scpi_usbtmc: write failed (%d)", ret);
			}
			usbtmc_tx_len = 0;
		}
	}
}

/* ── Public entry point ──────────────────────────────────────────────────── */

void start_scpi_usbtmc(void)
{
	/* Register the RX callback BEFORE creating the thread so that commands
	 * arriving immediately after USB enumeration (before the thread's first
	 * scheduling slot) are not silently dropped. */
	usbd_tmc_set_rx_cb(usbtmc_rx_cb, NULL);

	k_thread_create(&usbtmc_thread, usbtmc_stack,
			K_THREAD_STACK_SIZEOF(usbtmc_stack),
			usbtmc_thread_fn, NULL, NULL, NULL,
			K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&usbtmc_thread, "scpi_usbtmc");
}
