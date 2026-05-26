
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

/* -------------------------------------------------------------------------
 * Auto-save hook: persist network config whenever it changes, regardless of
 * whether the change came from the 'net' shell, netcfg, or application code.
 *
 * Events handled:
 *   NET_EVENT_IPV4_DHCP_START  — DHCP client started  → save mode=dhcp
 *   NET_EVENT_IPV4_ADDR_ADD    — manual address added  → save mode=static, ip, nm
 *   NET_EVENT_IPV4_ROUTER_ADD  — gateway set           → save gw
 *
 * NET_EVENT_IPV4_DHCP_BOUND is handled separately below for the printk log.
 * ------------------------------------------------------------------------- */

static struct net_mgmt_event_callback net_autosave_cb;

static void on_net_autosave(struct net_mgmt_event_callback *cb,
                            uint32_t event, struct net_if *iface)
{
  /* Use if/else — NET_EVENT_IPV4_* macros produce 64-bit values; switch case
   * labels require the constant to fit the expression type (uint32_t) and
   * produce -Woverflow.  if/else comparisons truncate silently, matching the
   * convention used throughout Zephyr's net_mgmt callback code. */

  char addr_str[NET_IPV4_ADDR_LEN];

  if (event == NET_EVENT_IPV4_DHCP_START) {
    /* net dhcpv4 client start <idx> — persist DHCP mode */
    strncpy(net_mode, "dhcp", sizeof(net_mode) - 1);
    net_mode[sizeof(net_mode) - 1] = '\0';
    settings_save_one("app/net/mode", net_mode, strlen(net_mode));
    printk("net: settings auto-saved: mode=dhcp\n");

  } else if (event == NET_EVENT_IPV4_ADDR_ADD) {
    /* net ipv4 add <idx> <ip> [nm] — only persist manually-set addresses */
    if (!cb->info || cb->info_length < sizeof(struct in_addr)) {
      return;
    }
    const struct in_addr *addr = (const struct in_addr *)cb->info;

    /* Walk the unicast table: confirm the address is MANUAL and grab the
     * netmask from the same entry (avoids net_if_ipv4_get_netmask_by_addr
     * whose return type struct net_in_addr may not be declared here). */
    struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;
    if (!ipv4) {
      return;
    }
    bool found = false;
    for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
      if (!ipv4->unicast[i].ipv4.is_used ||
          ipv4->unicast[i].ipv4.addr_type != NET_ADDR_MANUAL ||
          memcmp(&ipv4->unicast[i].ipv4.address.in_addr, addr,
                 sizeof(struct in_addr)) != 0) {
        continue;
      }

      net_addr_ntop(AF_INET, addr, addr_str, sizeof(addr_str));
      strncpy(net_ip, addr_str, sizeof(net_ip) - 1);
      net_ip[sizeof(net_ip) - 1] = '\0';
      settings_save_one("app/net/ip", net_ip, strlen(net_ip));

      net_addr_ntop(AF_INET, &ipv4->unicast[i].netmask,
                    addr_str, sizeof(addr_str));
      strncpy(net_nm, addr_str, sizeof(net_nm) - 1);
      net_nm[sizeof(net_nm) - 1] = '\0';
      settings_save_one("app/net/nm", net_nm, strlen(net_nm));

      strncpy(net_mode, "static", sizeof(net_mode) - 1);
      net_mode[sizeof(net_mode) - 1] = '\0';
      settings_save_one("app/net/mode", net_mode, strlen(net_mode));

      printk("net: settings auto-saved: mode=static ip=%s nm=%s\n",
             net_ip, net_nm);
      found = true;
      break;
    }
    if (!found) {
      return; /* DHCP-assigned or address not yet in table */
    }

  } else if (event == NET_EVENT_IPV4_ROUTER_ADD) {
    /* net ipv4 gateway <idx> <gw> */
    if (!cb->info || cb->info_length < sizeof(struct in_addr)) {
      return;
    }
    net_addr_ntop(AF_INET, (const struct in_addr *)cb->info,
                  addr_str, sizeof(addr_str));
    strncpy(net_gw, addr_str, sizeof(net_gw) - 1);
    net_gw[sizeof(net_gw) - 1] = '\0';
    settings_save_one("app/net/gw", net_gw, strlen(net_gw));
    printk("net: settings auto-saved: gw=%s\n", net_gw);
  }
}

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
  static bool autosave_registered;

  if (!autosave_registered) {
    net_mgmt_init_event_callback(&net_autosave_cb, on_net_autosave,
                                 NET_EVENT_IPV4_DHCP_START  |
                                 NET_EVENT_IPV4_ADDR_ADD    |
                                 NET_EVENT_IPV4_ROUTER_ADD);
    net_mgmt_add_event_callback(&net_autosave_cb);
    autosave_registered = true;
  }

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

/* =========================
 * Getters
 * ========================= */

const char *app_net_get_mode(void) { return net_mode; }
const char *app_net_get_ip(void)   { return net_ip; }
const char *app_net_get_gw(void)   { return net_gw; }
const char *app_net_get_nm(void)   { return net_nm; }

/* =========================
 * Setters
 *
 * Each setter updates the in-memory variable AND persists the value via
 * settings_save_one().  Using raw settings_save_one() from outside this
 * module only writes to NVS/file; it does NOT update the in-memory copy,
 * so app_net_apply() would see the old value.  Always use these setters
 * when changing network config at runtime.
 * ========================= */

int app_net_set_mode(const char *mode)
{
  strncpy(net_mode, mode, sizeof(net_mode) - 1);
  net_mode[sizeof(net_mode) - 1] = '\0';
  return settings_save_one("app/net/mode", net_mode, strlen(net_mode));
}

int app_net_set_ip(const char *ip)
{
  strncpy(net_ip, ip, sizeof(net_ip) - 1);
  net_ip[sizeof(net_ip) - 1] = '\0';
  return settings_save_one("app/net/ip", net_ip, strlen(net_ip));
}

int app_net_set_gw(const char *gw)
{
  strncpy(net_gw, gw, sizeof(net_gw) - 1);
  net_gw[sizeof(net_gw) - 1] = '\0';
  return settings_save_one("app/net/gw", net_gw, strlen(net_gw));
}

int app_net_set_nm(const char *nm)
{
  strncpy(net_nm, nm, sizeof(net_nm) - 1);
  net_nm[sizeof(net_nm) - 1] = '\0';
  return settings_save_one("app/net/nm", net_nm, strlen(net_nm));
}

/* =========================
 * Runtime re-apply
 * ========================= */

int app_net_reapply(void)
{
  struct net_if *iface = net_if_get_default();

  if (!iface) {
    printk("app_net_reapply: no default network interface\n");
    return -ENODEV;
  }

#if defined(CONFIG_NET_DHCPV4)
  /* Stop any running DHCP client so it doesn't race with the new config */
  net_dhcpv4_stop(iface);
#endif

  /* Remove all existing unicast addresses so the interface is clean */
  struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;
  if (ipv4) {
    for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
      if (ipv4->unicast[i].ipv4.is_used) {
        net_if_ipv4_addr_rm(iface,
            &ipv4->unicast[i].ipv4.address.in_addr);
      }
    }
  }

  return app_net_apply();
}

#endif /* CONFIG_NETWORKING */
