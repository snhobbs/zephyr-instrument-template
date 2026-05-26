/*
 * uart_tcp.h — TCP-to-UART raw passthrough (public API)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#if defined(CONFIG_APP_TCP_UART)
/**
 * @brief Start the TCP-to-UART passthrough server.
 *
 * Registers an interrupt-driven UART RX handler and spawns two threads:
 *   - tcp_uart_srv  — accepts one TCP client at a time; forwards TCP→UART
 *   - tcp_uart_send — drains UART RX ring buffer → TCP client
 *
 * Requires a 'tcp-uart' devicetree chosen node, e.g.:
 *   / { chosen { tcp-uart = &uart1; }; };
 */
void tcp_uart_start(void);
#endif /* CONFIG_APP_TCP_UART */

#ifdef __cplusplus
}
#endif
