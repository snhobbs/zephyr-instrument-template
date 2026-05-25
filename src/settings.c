
/*
 * Generic Zephyr settings module
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/printk.h>

/* CONFIG_SETTINGS_FILE: LittleFS is automounted at /disk by the fstab node
 * in the board overlay (zephyr,fstab,littlefs with automount).
 * CONFIG_SETTINGS_FILE_PATH="/disk/settings" points the backend at that
 * volume, so no manual fs_mount() is required here.
 */

#if defined(CONFIG_NETWORKING)
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_event.h>
#if defined(CONFIG_NET_DHCPV4)
#include <zephyr/net/dhcpv4.h>
#endif
#endif

/* =========================
 * Configuration
 * ========================= */

#define SETTINGS_ROOT_NAME "app"

/* =========================
 * Stored values (defaults)
 * ========================= */

uint32_t app_counter = 0;
int32_t app_offset = 0;
char app_name[16] = "default";

/* Network settings — defaults apply when NVS is empty (first boot).
 * Stored under app/net/{mode,ip,gw,nm}.
 * "mode" is either "dhcp" or "static".
 */
#if defined(CONFIG_NETWORKING)
static char net_mode[8]  = "dhcp";
static char net_ip[16]   = "192.168.7.2";
static char net_gw[16]   = "192.168.7.1";
static char net_nm[16]   = "255.255.255.0";
#endif

/* =========================
 * Settings handler
 * ========================= */

static int app_settings_set(const char *name, size_t len,
                            settings_read_cb read_cb, void *cb_arg) {
  const char *next;
  int rc;

  if (settings_name_steq(name, "counter", &next) && !next) {
    if (len != sizeof(app_counter)) {
      return -EINVAL;
    }
    return read_cb(cb_arg, &app_counter, sizeof(app_counter));
  }

  if (settings_name_steq(name, "offset", &next) && !next) {
    if (len != sizeof(app_offset)) {
      return -EINVAL;
    }
    return read_cb(cb_arg, &app_offset, sizeof(app_offset));
  }

  if (settings_name_steq(name, "name", &next) && !next) {
    if (len >= sizeof(app_name)) {
      return -EINVAL;
    }
    rc = read_cb(cb_arg, app_name, sizeof(app_name));
    if (rc > 0) {
      app_name[rc - 1] = '\0';
    }
    return rc;
  }

#if defined(CONFIG_NETWORKING)
  if (settings_name_steq(name, "net/mode", &next) && !next) {
    if (len >= sizeof(net_mode)) {
      return -EINVAL;
    }
    rc = read_cb(cb_arg, net_mode, sizeof(net_mode));
    if (rc > 0) {
      net_mode[rc] = '\0';
    }
    return rc;
  }

  if (settings_name_steq(name, "net/ip", &next) && !next) {
    if (len >= sizeof(net_ip)) {
      return -EINVAL;
    }
    rc = read_cb(cb_arg, net_ip, sizeof(net_ip));
    if (rc > 0) {
      net_ip[rc] = '\0';
    }
    return rc;
  }

  if (settings_name_steq(name, "net/gw", &next) && !next) {
    if (len >= sizeof(net_gw)) {
      return -EINVAL;
    }
    rc = read_cb(cb_arg, net_gw, sizeof(net_gw));
    if (rc > 0) {
      net_gw[rc] = '\0';
    }
    return rc;
  }

  if (settings_name_steq(name, "net/nm", &next) && !next) {
    if (len >= sizeof(net_nm)) {
      return -EINVAL;
    }
    rc = read_cb(cb_arg, net_nm, sizeof(net_nm));
    if (rc > 0) {
      net_nm[rc] = '\0';
    }
    return rc;
  }
#endif /* CONFIG_NETWORKING */

  return -ENOENT;
}

static int app_settings_commit(void) {
  /* Called after all settings are loaded */
  printk("Settings loaded: counter=%u offset=%d name=%s\n", app_counter,
         app_offset, app_name);
#if defined(CONFIG_NETWORKING)
  printk("Network mode: %s", net_mode);
  if (strcmp(net_mode, "static") == 0) {
    printk(" ip=%s gw=%s nm=%s", net_ip, net_gw, net_nm);
  }
  printk("\n");
#endif
  return 0;
}

static int app_settings_export(int (*cb)(const char *name, const void *value,
                                         size_t len)) {
  cb("app/counter", &app_counter, sizeof(app_counter));
  cb("app/offset", &app_offset, sizeof(app_offset));
  cb("app/name", app_name, strlen(app_name) + 1);
#if defined(CONFIG_NETWORKING)
  cb("app/net/mode", net_mode, strlen(net_mode) + 1);
  cb("app/net/ip",   net_ip,   strlen(net_ip)   + 1);
  cb("app/net/gw",   net_gw,   strlen(net_gw)   + 1);
  cb("app/net/nm",   net_nm,   strlen(net_nm)    + 1);
#endif
  return 0;
}

static struct settings_handler app_settings = {
    .name = SETTINGS_ROOT_NAME,
    .h_set = app_settings_set,
    .h_commit = app_settings_commit,
    .h_export = app_settings_export,
};

/* =========================
 * Initialization
 * ========================= */

int app_settings_init(void) {
  int rc;

  rc = settings_subsys_init();
  if (rc) {
    printk("settings init failed (%d)\n", rc);
    return rc;
  }

  rc = settings_register(&app_settings);
  if (rc) {
    printk("settings register failed (%d)\n", rc);
    return rc;
  }

  settings_load();
  return 0;
}

/* =========================
 * Network application
 * ========================= */

#if defined(CONFIG_NETWORKING)

#if defined(CONFIG_NET_DHCPV4)
static struct net_mgmt_event_callback dhcp_cb;

static void on_dhcp_bound(struct net_mgmt_event_callback *cb,
                          uint32_t event, struct net_if *iface)
{
  if (event != NET_EVENT_IPV4_DHCP_BOUND) {
    return;
  }

  /* Find and print the DHCP-assigned address */
  struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;
  if (!ipv4) {
    return;
  }
  for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
    if (ipv4->unicast[i].ipv4.is_used &&
        ipv4->unicast[i].ipv4.addr_type == NET_ADDR_DHCP) {
      char addr_str[NET_IPV4_ADDR_LEN];
      net_addr_ntop(AF_INET,
                    &ipv4->unicast[i].ipv4.address.in_addr,
                    addr_str, sizeof(addr_str));
      printk("DHCP address acquired: %s\n", addr_str);
      break;
    }
  }
}
#endif /* CONFIG_NET_DHCPV4 */

int app_net_apply(void)
{
  struct net_if *iface = net_if_get_default();

  if (!iface) {
    printk("app_net_apply: no default network interface\n");
    return -ENODEV;
  }

  if (strcmp(net_mode, "static") == 0) {
    struct in_addr addr, gw, nm;

    if (net_addr_pton(AF_INET, net_ip, &addr) < 0 ||
        net_addr_pton(AF_INET, net_gw, &gw)   < 0 ||
        net_addr_pton(AF_INET, net_nm, &nm)    < 0) {
      printk("app_net_apply: invalid static address(es) — falling back to DHCP\n");
      goto start_dhcp;
    }

    net_if_ipv4_addr_add(iface, &addr, NET_ADDR_MANUAL, 0);
    net_if_ipv4_set_gw(iface, &gw);
    net_if_ipv4_set_netmask_by_addr(iface, &addr, &nm);
    printk("Static IP configured: %s gw %s nm %s\n", net_ip, net_gw, net_nm);
    return 0;
  }

start_dhcp:
#if defined(CONFIG_NET_DHCPV4)
  net_mgmt_init_event_callback(&dhcp_cb, on_dhcp_bound,
                                NET_EVENT_IPV4_DHCP_BOUND);
  net_mgmt_add_event_callback(&dhcp_cb);

  /* NET_CONFIG_AUTO_INIT may have already obtained a lease before main()
   * ran.  Only (re-)start DHCP if the interface has no address yet — this
   * handles the case where the init window timed out before the link came
   * up, without disturbing an existing lease. */
  bool has_addr = false;
  struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;
  if (ipv4) {
    for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
      if (ipv4->unicast[i].ipv4.is_used) {
        has_addr = true;
        break;
      }
    }
  }

  if (!has_addr) {
    net_dhcpv4_start(iface);
    printk("DHCPv4 started\n");
  } else {
    printk("DHCPv4 lease already active — skipping restart\n");
  }
#else
  printk("app_net_apply: DHCP mode requested but CONFIG_NET_DHCPV4 not enabled\n");
  return -ENOTSUP;
#endif
  return 0;
}

#endif /* CONFIG_NETWORKING */
