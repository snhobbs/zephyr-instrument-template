/*
 * uart_tcp.c — TCP-to-UART raw passthrough
 *
 * Listens for one TCP client at a time on CONFIG_APP_TCP_UART_PORT and
 * bridges it to the UART device selected by the 'tcp-uart' devicetree
 * chosen property.  All bytes received from the TCP client are forwarded
 * byte-for-byte to UART TX; all bytes received on UART RX are forwarded
 * to the TCP client.  No protocol processing is performed.
 *
 * Architecture:
 *
 *   Interrupt-driven UART RX → ring buffer  (ISR context)
 *          ↓
 *   tcp_uart_send thread drains ring buffer → zsock_send()
 *
 *   zsock_recv() → uart_poll_out()           (tcp_uart_srv thread)
 *
 * The ISR only writes to the ring buffer while a TCP client is connected
 * (checked via an atomic fd).  This means the ring buffer is always empty
 * on a new client connection — no stale data is forwarded on reconnect.
 *
 * Devicetree chosen property required:
 *   /chosen { tcp-uart = &uart_node; }  (CONFIG_APP_TCP_UART)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "uart_tcp.h"

#include <errno.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/ring_buffer.h>

/* =========================================================================
 * Configuration constants
 * ========================================================================= */

#define TCP_UART_RX_BUF_SIZE 1024  /* UART RX ring buffer depth (bytes)  */
#define TCP_UART_SENDER_STACK 1024 /* tcp_uart_send thread stack (bytes)  */
#define TCP_UART_SERVER_STACK 2048 /* tcp_uart_srv  thread stack (bytes)  */

/* =========================================================================
 * Static resources — single UART / single client instance
 * ========================================================================= */

BUILD_ASSERT(
    DT_HAS_CHOSEN(tcp_uart),
    "CONFIG_APP_TCP_UART requires a 'tcp-uart' chosen node in devicetree");

static const struct device *const uart_dev = DEVICE_DT_GET(DT_CHOSEN(tcp_uart));

RING_BUF_DECLARE(uart_rx_rb, TCP_UART_RX_BUF_SIZE);
static K_SEM_DEFINE(uart_rx_sem, 0, 1);

/* Shared between ISR and sender thread.  -1 means no client connected. */
static atomic_t tcp_client_fd = ATOMIC_INIT(-1);

#define LOG_LEVEL 4
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(tcp_uart);

/* =========================================================================
 * ISR — interrupt-driven UART RX producer
 *
 * Data is written to the ring buffer only while a TCP client is connected.
 * Checking the atomic before ring_buf_put avoids accumulating bytes that
 * would arrive stale on the next client's connection.
 * ========================================================================= */

static void uart_rx_isr(const struct device *dev, void *user_data) {
  ARG_UNUSED(user_data);

  if (!uart_irq_update(dev) || !uart_irq_rx_ready(dev)) {
    return;
  }

  uint8_t tmp[64];
  int n;

  while ((n = uart_fifo_read(dev, tmp, sizeof(tmp))) > 0) {
    if (atomic_get(&tcp_client_fd) >= 0) {
      ring_buf_put(&uart_rx_rb, tmp, (uint32_t)n);
      k_sem_give(&uart_rx_sem);
    }
  }
}

/* =========================================================================
 * Sender thread — UART RX ring buffer → TCP TX
 * ========================================================================= */

K_THREAD_STACK_DEFINE(tcp_uart_sender_stack, TCP_UART_SENDER_STACK);
static struct k_thread sender_tid;

static void tcp_uart_sender_fn(void *a, void *b, void *c) {
  ARG_UNUSED(a);
  ARG_UNUSED(b);
  ARG_UNUSED(c);

  uint8_t buf[64];
  uint32_t n;

  for (;;) {
    k_sem_take(&uart_rx_sem, K_FOREVER);

    int fd = (int)atomic_get(&tcp_client_fd);

    if (fd < 0) {
      /* Client disconnected between sem_give and sem_take.
       * Drain any bytes that may have been written in the
       * narrow ISR race window before atomic was cleared. */
      ring_buf_reset(&uart_rx_rb);
      continue;
    }

    do {
      n = ring_buf_get(&uart_rx_rb, buf, sizeof(buf));
      if (n > 0) {
        if (zsock_send(fd, buf, n, 0) < 0) {
          /* Send failed — server thread will detect
           * the disconnection via recv() <= 0. */
          break;
        }
      }
    } while (n > 0);
  }
}

/* =========================================================================
 * Server thread — TCP accept + recv → UART TX
 * ========================================================================= */

K_THREAD_STACK_DEFINE(tcp_uart_server_stack, TCP_UART_SERVER_STACK);
static struct k_thread server_tid;

static void tcp_uart_server_fn(void *a, void *b, void *c) {
  ARG_UNUSED(a);
  ARG_UNUSED(b);
  ARG_UNUSED(c);

  int server = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

  if (server < 0) {
    printk("tcp_uart: socket failed: %d\n", errno);
    return;
  }

  int opt = 1;

  zsock_setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  struct sockaddr_in addr = {
      .sin_family = AF_INET,
      .sin_port = htons(CONFIG_APP_TCP_UART_PORT),
      .sin_addr = {.s_addr = INADDR_ANY},
  };

  if (zsock_bind(server, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    printk("tcp_uart: bind failed: %d\n", errno);
    zsock_close(server);
    return;
  }

  zsock_listen(server, 1);

  printk("tcp_uart: listening on port %d\n", CONFIG_APP_TCP_UART_PORT);
  LOG_INF("tcp_uart: listening on port %d\n", CONFIG_APP_TCP_UART_PORT);

  for (;;) {
    int client = zsock_accept(server, NULL, NULL);

    if (client < 0) {
      continue;
    }

    /* Publish fd — ISR begins buffering UART RX data */
    atomic_set(&tcp_client_fd, client);

    uint8_t buf[256];
    int ret;

    /* Forward TCP RX → UART TX */
    while ((ret = zsock_recv(client, buf, sizeof(buf), 0)) > 0) {
      for (int i = 0; i < ret; i++) {
        uart_poll_out(uart_dev, buf[i]);
        LOG_INF("%c", buf[i]);
      }
    }

    /* Client disconnected — stop ISR buffering */
    atomic_set(&tcp_client_fd, -1);
    zsock_close(client);

    /* Wake sender so it drains any residual ring-buffer entries */
    k_sem_give(&uart_rx_sem);
  }
}

/* =========================================================================
 * Public entry point
 * ========================================================================= */

void tcp_uart_start(void) {
  if (!device_is_ready(uart_dev)) {
    printk("tcp_uart: UART device not ready\n");
    return;
  }

  uart_irq_callback_user_data_set(uart_dev, uart_rx_isr, NULL);
  uart_irq_rx_enable(uart_dev);

  k_thread_create(&sender_tid, tcp_uart_sender_stack,
                  K_THREAD_STACK_SIZEOF(tcp_uart_sender_stack),
                  tcp_uart_sender_fn, NULL, NULL, NULL, K_PRIO_PREEMPT(10), 0,
                  K_NO_WAIT);
  k_thread_name_set(&sender_tid, "tcp_uart_send");

  k_thread_create(&server_tid, tcp_uart_server_stack,
                  K_THREAD_STACK_SIZEOF(tcp_uart_server_stack),
                  tcp_uart_server_fn, NULL, NULL, NULL, K_PRIO_COOP(7), 0,
                  K_NO_WAIT);
  k_thread_name_set(&server_tid, "tcp_uart_srv");
}
