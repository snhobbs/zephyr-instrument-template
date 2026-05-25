/*
 * scpi_serial.c — SCPI serial backend
 *
 * Works with any Zephyr UART device — hardware UART or USB CDC-ACM — through
 * the 'scpi-serial' devicetree alias.  Both port types are driven identically
 * via the standard UART interrupt API; no distinction is made between them.
 *
 * Architecture mirrors the Zephyr shell serial backend:
 *
 *   Interrupt-driven RX → ring buffer  (ISR context)
 *          ↓
 *   Thread drains ring buffer → SCPI_Input()
 *          ↓
 *   SCPI response via uart_poll_out()  (TX, simple and safe with RX IRQ only)
 *
 * The UART device is passed as user_data to the IRQ callback (shell style)
 * and stored in scpi_ctx.user_context for use by the write callback (TCP
 * style).  No CONTAINER_OF or pointer-heavy instance struct is required.
 *
 * Devicetree chosen property required:
 *   /chosen { scpi-serial = &uart_node; }  (CONFIG_APP_SCPI_SERIAL)
 */

#include "scpi_serial.h"
#include "scpi_commands.h"

#include <scpi/scpi.h>
#include <zephyr/app_version.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>

/* =========================================================================
 * Static resources — single UART instance
 * ========================================================================= */

#define SCPI_SERIAL_RX_BUF_SIZE 1024
#define SCPI_SERIAL_INPUT_BUF_LEN 256
#define SCPI_SERIAL_ERR_QUEUE_LEN 8
#define SCPI_SERIAL_STACK_SIZE 1536

BUILD_ASSERT(DT_HAS_CHOSEN(scpi_serial),
	"CONFIG_APP_SCPI_SERIAL requires a 'scpi-serial' chosen node in devicetree");

static const struct device *const scpi_dev =
	DEVICE_DT_GET(DT_CHOSEN(scpi_serial));

RING_BUF_DECLARE(scpi_rx_rb, SCPI_SERIAL_RX_BUF_SIZE);
K_SEM_DEFINE(scpi_rx_sem, 0, 1);

static scpi_t scpi_ctx;
static char scpi_input_buf[SCPI_SERIAL_INPUT_BUF_LEN];
static scpi_error_t scpi_err_queue[SCPI_SERIAL_ERR_QUEUE_LEN];

/* =========================================================================
 * SCPI interface callbacks
 *
 * The UART device pointer is stored in scpi_ctx.user_context at init time
 * (same pattern as the TCP backend).
 * ========================================================================= */

static size_t serial_scpi_write(scpi_t *ctx, const char *data, size_t len) {
  const struct device *dev = ctx->user_context;

  for (size_t i = 0; i < len; i++) {
    uart_poll_out(dev, (unsigned char)data[i]);
  }
  return len;
}

static int serial_scpi_error(scpi_t *ctx, int_fast16_t err) {
  char buf[48];
  int n = snprintf(buf, sizeof(buf), "SCPI Error: %d\r\n", (int)err);

  if (n > 0) {
    (void)serial_scpi_write(ctx, buf, (size_t)n);
  }
  return SCPI_RES_OK;
}

static scpi_result_t serial_scpi_control(scpi_t *ctx, scpi_ctrl_name_t ctrl,
                                         scpi_reg_val_t val) {
  char buf[48];
  int n;

  if (ctrl == SCPI_CTRL_SRQ) {
    n = snprintf(buf, sizeof(buf), "**SRQ: 0x%X\r\n", val);
  } else {
    n = snprintf(buf, sizeof(buf), "**CTRL %02x: 0x%X\r\n", ctrl, val);
  }
  if (n > 0) {
    (void)serial_scpi_write(ctx, buf, (size_t)n);
  }
  return SCPI_RES_OK;
}

static scpi_result_t serial_scpi_flush(scpi_t *ctx) {
  ARG_UNUSED(ctx);
  return SCPI_RES_OK;
}

static scpi_result_t serial_scpi_reset(scpi_t *ctx) {
  ARG_UNUSED(ctx);
  return SCPI_RES_OK;
}

static const scpi_interface_t scpi_iface = {
    .error = serial_scpi_error,
    .write = serial_scpi_write,
    .control = serial_scpi_control,
    .flush = serial_scpi_flush,
    .reset = serial_scpi_reset,
};

/* =========================================================================
 * ISR — interrupt-driven RX producer (shell style: device via user_data)
 * ========================================================================= */

static void scpi_rx_isr(const struct device *dev, void *user_data) {
  ARG_UNUSED(user_data);

  if (!uart_irq_update(dev) || !uart_irq_rx_ready(dev)) {
    return;
  }

  uint8_t tmp[64];
  int n;

  while ((n = uart_fifo_read(dev, tmp, sizeof(tmp))) > 0) {
    ring_buf_put(&scpi_rx_rb, tmp, (uint32_t)n);
    k_sem_give(&scpi_rx_sem);
  }
}

/* =========================================================================
 * Thread — ring-buffer consumer → SCPI_Input
 * ========================================================================= */

K_THREAD_STACK_DEFINE(scpi_serial_stack, SCPI_SERIAL_STACK_SIZE);
static struct k_thread scpi_serial_thread;

static void scpi_serial_thread_fn(void *a, void *b, void *c) {
  ARG_UNUSED(a);
  ARG_UNUSED(b);
  ARG_UNUSED(c);

  SCPI_Init(&scpi_ctx, g_scpi_commands_table, (scpi_interface_t *)&scpi_iface,
            scpi_units_def, COMPANY, BOARD_IDENTITY,
            APP_VERSION_EXTENDED_STRING, "", scpi_input_buf,
            ARRAY_SIZE(scpi_input_buf), scpi_err_queue,
            ARRAY_SIZE(scpi_err_queue));

  /* Store device pointer for write callback — same pattern as TCP. */
  scpi_ctx.user_context = (void *)scpi_dev;

  uart_irq_callback_user_data_set(scpi_dev, scpi_rx_isr, NULL);
  uart_irq_rx_enable(scpi_dev);

  uint8_t buf[64];
  uint32_t n;

  while (true) {
    (void)k_sem_take(&scpi_rx_sem, K_FOREVER);

    while ((n = ring_buf_get(&scpi_rx_rb, buf, sizeof(buf))) > 0) {
      SCPI_Input(&scpi_ctx, (char *)buf, (int)n);
    }
  }
}

/* =========================================================================
 * Public entry point
 * ========================================================================= */

void start_scpi_serial(void) {
  if (!device_is_ready(scpi_dev)) {
    printk("scpi_serial: device not ready\n");
    return;
  }

  k_thread_create(&scpi_serial_thread, scpi_serial_stack,
                  K_THREAD_STACK_SIZEOF(scpi_serial_stack),
                  scpi_serial_thread_fn, NULL, NULL, NULL,
                  K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
  k_thread_name_set(&scpi_serial_thread, "scpi_serial");
}
