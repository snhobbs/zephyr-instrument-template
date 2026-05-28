/*
 * Copyright (c) 2016 Intel Corporation.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/bindesc.h>

#include <zephyr/app_version.h>
#include <zephyr/console/console.h>
#include <zephyr/console/tty.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/dsp/print_format.h>
#include <zephyr/kernel.h>
#include <zephyr/rtio/rtio.h>
#if CONFIG_SHELL_BACKEND_TELNET
#include <zephyr/shell/shell_telnet.h>
#endif
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util_macro.h>

#include <zephyr/device.h>
#include <zephyr/logging/log.h>

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/net/dns_sd.h>
#include <zephyr/net/hostname.h>
#include <zephyr/net/net_config.h>

#define WORKQ_STACK_SIZE 1024
#define WORKQ_PRIORITY K_LOWEST_APPLICATION_THREAD_PRIO

K_THREAD_STACK_DEFINE(workq_stack, WORKQ_STACK_SIZE);
static struct k_work_q workq;
#if CONFIG_APP_BLINKY
#include "led.h"
K_WORK_DEFINE(led_work, led_work_handler);

void led_timer_handler(struct k_timer *timer_id) {
  k_work_submit_to_queue(&workq, &led_work);
}

K_TIMER_DEFINE(timer, led_timer_handler, NULL);

void start_led_timer() {
  k_timer_start(&timer, K_MSEC(0), K_MSEC(CONFIG_SAMPLE_LED_UPDATE_DELAY));
}

#else
void setup_leds() {}
void led_work_handler(struct k_work *work) {}
#endif

#if CONFIG_SETTINGS
#include "settings.h"
#endif

#if CONFIG_APP_SCPI_CONSOLE
#include "scpi/scpi_console.h"
#endif
#if CONFIG_APP_SCPI_TCP
#include "scpi/scpi_tcp.h"
#endif
#if defined(CONFIG_APP_SCPI_SERIAL)
#include "scpi/scpi_serial.h"
#endif
#if defined(CONFIG_APP_SCPI_USBTMC)
#include "scpi/scpi_usbtmc.h"
#endif
#if CONFIG_APP_LOG_NET
#include "log_net.h"
#endif
#if CONFIG_APP_TCP_UART
#include "uart_tcp/uart_tcp.h"
#endif
#if CONFIG_APP_TIME_SYNC
#include "time_sync.h"
#endif
#if CONFIG_APP_HTTP_SERVER
#include "http/http_server.h"
#endif
#if CONFIG_USB_DEVICE_STACK_NEXT
#include "usb/usbd_init.h"
#endif

#define SOCK_ID_CLIENT 2
#define BINDESC_ID_APP_VERSION_STRING APP_VERSION

// BUILD_ASSERT(DT_NODE_HAS_COMPAT(DT_CHOSEN(zephyr_console),
// zephyr_cdc_acm_uart),
//              "Console device is not ACM CDC UART device");

/* Declare the timer */
#define LOG_LEVEL 4
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(main);

#if CONFIG_RETENTION_BOOT_MODE
#include <zephyr/retention/bootmode.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/reboot.h>
static int cmd_mcuboot_serial(const struct shell *sh, size_t argc,
                              char **argv) {

  shell_print(sh, "\n");
  int rc = bootmode_set(BOOT_MODE_TYPE_BOOTLOADER);

  if (rc == 0)
    sys_reboot(SYS_REBOOT_WARM);

  return 0;
}

SHELL_CMD_REGISTER(serial_recovery, NULL, "Serial recovery",
                   cmd_mcuboot_serial);
#endif /* CONFIG_RETENTION_BOOT_MODE */
#if CONFIG_SHELL_BACKEND_TELNET
extern struct shell_telnet *sh_telnet;
#endif

/* DNS-SD service records — must be at file scope so the mDNS responder can
 * iterate the .subsys.dns_sd linker section before main() runs.  Placing
 * them inside main() as local statics works with today's GCC but is not
 * guaranteed by the C++ standard. */
#if CONFIG_APP_SCPI_TCP
DNS_SD_REGISTER_TCP_SERVICE(scpi_sd, CONFIG_NET_HOSTNAME, "_scpi-raw", "local",
                            DNS_SD_EMPTY_TXT, CONFIG_APP_SCPI_PORT);
#endif

#if CONFIG_APP_LOG_NET
DNS_SD_REGISTER_TCP_SERVICE(log_sd, CONFIG_NET_HOSTNAME, "_log-tcp", "local",
                            DNS_SD_EMPTY_TXT, CONFIG_APP_LOG_NET_PORT);

#endif

#if CONFIG_APP_HTTP_SERVER
DNS_SD_REGISTER_TCP_SERVICE(http_sd, CONFIG_NET_HOSTNAME, "_http", "local",
                            DNS_SD_EMPTY_TXT, CONFIG_APP_HTTP_PORT);
#endif

#if CONFIG_MCUMGR_TRANSPORT_UDP
/* Advertise the SMP/mcumgr UDP endpoint so it is discoverable even when
 * the device has a DHCP address.
 * mcumgr --conntype udp --connstring <mdns-name>.local:1337 */
DNS_SD_REGISTER_UDP_SERVICE(mcumgr_sd, CONFIG_NET_HOSTNAME, "_mcumgr", "local",
                            DNS_SD_EMPTY_TXT, CONFIG_MCUMGR_TRANSPORT_UDP_PORT);
#endif

#if CONFIG_SHELL_BACKEND_TELNET
DNS_SD_REGISTER_TCP_SERVICE(telnet_sd, CONFIG_NET_HOSTNAME, "_shell-telnet",
                            "local", DNS_SD_EMPTY_TXT,
                            CONFIG_SHELL_TELNET_PORT);
#endif

#if CONFIG_APP_TCP_UART
DNS_SD_REGISTER_TCP_SERVICE(uart_tcp_sd, CONFIG_NET_HOSTNAME, "_uart-tcp",
                            "local", DNS_SD_EMPTY_TXT,
                            CONFIG_APP_TCP_UART_PORT);
#endif

int main(void) {
#if CONFIG_USB_DEVICE_STACK_NEXT
  /* Initialise USB before any service that depends on CDC-ACM UARTs
   * (console, shell, SCPI serial).  On VBUS-capable controllers the
   * message callback will call usbd_enable() when the cable is inserted. */
  if (app_usbd_init()) {
    LOG_ERR("USB init failed — CDC-ACM services may not be available");
  }
#endif

#if CONFIG_APP_BLINKY
  k_work_queue_start(&workq, workq_stack, K_THREAD_STACK_SIZEOF(workq_stack),
                     WORKQ_PRIORITY, NULL);
  setup_leds();
  start_led_timer();
#endif

#if CONFIG_APP_SCPI_CONSOLE
  console_init();
  start_scpi_thread();
#endif

#if CONFIG_SETTINGS
  const int retval = app_settings_init();
  if (retval) {
    LOG_ERR("Settings init failed: %d", retval);
  }
#endif

  /* Apply network settings from NVS (DHCP or static IP).
   * NET_CONFIG_AUTO_INIT may still be waiting for a DHCP lease in the
   * background; app_net_apply() will skip net_dhcpv4_start() if a lease
   * was already obtained, and will re-start DHCP if the init window timed
   * out before the link came up. */
#if CONFIG_SETTINGS && defined(CONFIG_NETWORKING)
  app_net_apply();
#endif

  /* Start all network services immediately — do NOT block here for time sync.
   * time_sync_sntp() loops until an NTP server responds, which requires a
   * DHCP-provided DNS server.  Placing it before service startup would
   * prevent SCPI/HTTP from ever binding if the NTP server is unreachable. */
#if CONFIG_APP_SCPI_TCP
  LOG_INF("SCPI TCP Start");
  start_scpi_tcp_server();
#endif

#if CONFIG_APP_SCPI_SERIAL
  LOG_INF("SCPI Serial Start");
  start_scpi_serial();
#endif

#if CONFIG_APP_SCPI_USBTMC
  LOG_INF("SCPI USB TMC Start");
  start_scpi_usbtmc();
#endif

#if CONFIG_APP_LOG_NET
  LOG_INF("Net Log Start");
  log_net_start();
#endif

#if CONFIG_APP_TCP_UART
  LOG_INF("TCP-UART Start");
  tcp_uart_start();
#endif

#if CONFIG_APP_HTTP_SERVER
  LOG_INF("HTTP Server Start");
  start_http_server();
#endif

#if CONFIG_NET_HOSTNAME_ENABLE
  LOG_INF("mDNS: %s.local", net_hostname_get());
#endif
  /* Sync the wall clock after all services are up.  This call blocks until
   * NTP responds (retrying every CONFIG_APP_TIME_SYNC_RETRY_DELAY_MS ms),
   * but at this point the device is already reachable over the network. */
#if CONFIG_APP_TIME_SYNC
  time_sync_sntp();
#endif

  return 0;
}
