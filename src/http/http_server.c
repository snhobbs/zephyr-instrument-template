/*
 * HTTP file server — serves static files from CONFIG_APP_HTTP_WWW_ROOT
 * on the LittleFS partition (/disk/www by default).
 *
 * URL → filesystem path mapping (handled by Zephyr STATIC_FS resource):
 *   GET /           → <www_root>/index.html
 *   GET /style.css  → <www_root>/style.css
 *   GET /js/app.js  → <www_root>/js/app.js
 *
 * Content-Type is inferred from the file extension by the HTTP server
 * (html→text/html, css→text/css, js→application/javascript, etc.).
 *
 * --- Uploading files at runtime ---
 *
 * mcumgr FS group is enabled on UDP port 1337.  Use the mcumgr CLI:
 *
 *   mcumgr --conntype udp --connstring <device-ip>:1337 \
 *       fs upload ./index.html /disk/www/index.html
 *
 * Or via the Telnet shell (for small files):
 *
 *   mcumgr --conntype udp --connstring <device-ip>:1337 fs ls /disk/www
 *
 * --- Building the initial LittleFS image ---
 *
 *   cmake --build <build_dir> --target lfs_image
 *   west flash --runner jlink --hex-file disk.img \
 *       --flash-opt="--base-address=<storage_partition_offset>"
 */

#include "http_server.h"

#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/net_if.h>

LOG_MODULE_REGISTER(http_server, LOG_LEVEL_INF);

static uint16_t http_port = CONFIG_APP_HTTP_PORT;

HTTP_SERVICE_DEFINE(scpi_http_svc, NULL, &http_port,
                    CONFIG_APP_HTTP_MAX_CLIENTS, 8, NULL, NULL, NULL);

static struct http_resource_detail_static_fs www_detail = {
    .common =
        {
            .type = HTTP_RESOURCE_TYPE_STATIC_FS,
            .bitmask_of_supported_http_methods = BIT(HTTP_GET),
        },
    .fs_path = CONFIG_APP_HTTP_WWW_ROOT,
};
HTTP_RESOURCE_DEFINE(www_root, scpi_http_svc, "/", &www_detail);

/* =========================================================================
 * Startup thread — defers http_server_start() until IPv4 is assigned.
 * ========================================================================= */

K_THREAD_STACK_DEFINE(http_startup_stack, CONFIG_APP_HTTP_STARTUP_STACK_SIZE);
static struct k_thread http_startup_thread;

static void http_startup_thread_fn(void *a, void *b, void *c) {
  ARG_UNUSED(a);
  ARG_UNUSED(b);
  ARG_UNUSED(c);

  struct net_if *iface = net_if_get_default();
  int waited_ms = 0;

  while (net_if_ipv4_get_global_addr(iface, NET_ADDR_PREFERRED) == NULL) {
    k_sleep(K_MSEC(200));
    waited_ms += 200;
    if (waited_ms >= 60000) {
      LOG_WRN("No IPv4 after 60 s — starting HTTP server anyway");
      break;
    }
  }

  /* Ensure the www root directory exists so mcumgr uploads work even
   * on a fresh board that has never had disk.img flashed. */
  struct fs_dirent entry;
  int rc = fs_stat(CONFIG_APP_HTTP_WWW_ROOT, &entry);

  if (rc == -ENOENT) {
    rc = fs_mkdir(CONFIG_APP_HTTP_WWW_ROOT);
    if (rc < 0) {
      LOG_WRN("Could not create %s (%d) — uploads will fail until "
              "the directory exists",
              CONFIG_APP_HTTP_WWW_ROOT, rc);
    } else {
      LOG_INF("Created %s", CONFIG_APP_HTTP_WWW_ROOT);
    }
  }

  LOG_INF("HTTP server on port %d (root: %s)", (int)http_port,
          CONFIG_APP_HTTP_WWW_ROOT);
  http_server_start();
}

void start_http_server(void) {
  static bool started;

  if (started) {
    return;
  }
  started = true;

  k_thread_create(&http_startup_thread, http_startup_stack,
                  K_THREAD_STACK_SIZEOF(http_startup_stack),
                  http_startup_thread_fn, NULL, NULL, NULL,
                  K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
  k_thread_name_set(&http_startup_thread, "http_start");
}
