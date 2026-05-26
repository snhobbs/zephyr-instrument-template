/*
 * Network configuration shell commands
 *
 * Provides a 'netcfg' top-level command with subcommands:
 *
 *   netcfg show                       — print stored settings and live addresses
 *   netcfg dhcp                       — switch to DHCP and apply
 *   netcfg static <ip> <gw> [nm]      — set static IP and apply
 *
 * Persistence is handled automatically by the net_mgmt auto-save hook in
 * settings.c — no explicit settings_save_one() calls are needed here.
 * The standard 'net' shell commands (net ipv4 add/del/gateway,
 * net dhcpv4 client start/stop) also persist automatically via that hook.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#if defined(CONFIG_NET_DHCPV4)
#include <zephyr/net/dhcpv4.h>
#endif

#include "settings.h"

/* -------------------------------------------------------------------------
 * netcfg show
 * ------------------------------------------------------------------------- */

static int cmd_netcfg_show(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	/* Stored (persistent) settings */
	shell_print(sh, "Stored settings:");
	shell_print(sh, "  mode : %s", app_net_get_mode());
	if (strcmp(app_net_get_mode(), "static") == 0) {
		shell_print(sh, "  ip   : %s", app_net_get_ip());
		shell_print(sh, "  gw   : %s", app_net_get_gw());
		shell_print(sh, "  nm   : %s", app_net_get_nm());
	}

	/* Live interface state */
	struct net_if *iface = net_if_get_default();
	if (!iface) {
		shell_warn(sh, "No default network interface");
		return 0;
	}

	shell_print(sh, "Live addresses:");
	struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;
	bool any = false;

	if (ipv4) {
		for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
			if (!ipv4->unicast[i].ipv4.is_used) {
				continue;
			}
			any = true;
			char addr_str[NET_IPV4_ADDR_LEN];
			net_addr_ntop(AF_INET,
				      &ipv4->unicast[i].ipv4.address.in_addr,
				      addr_str, sizeof(addr_str));
			const char *type;
			switch (ipv4->unicast[i].ipv4.addr_type) {
			case NET_ADDR_DHCP:   type = "DHCP";   break;
			case NET_ADDR_MANUAL: type = "static"; break;
			default:              type = "other";  break;
			}
			shell_print(sh, "  %s  (%s)", addr_str, type);
		}
	}

	if (!any) {
		shell_print(sh, "  (none — link down or DHCP pending)");
	}

	return 0;
}

/* -------------------------------------------------------------------------
 * netcfg dhcp
 * ------------------------------------------------------------------------- */

static int cmd_netcfg_dhcp(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	/* Update in-memory mode so app_net_apply() starts DHCP.
	 * app_net_set_mode() also calls settings_save_one(), but
	 * NET_EVENT_IPV4_DHCP_START will fire during reapply and save it
	 * again via the auto-save hook — redundant but harmless. */
	app_net_set_mode("dhcp");

	shell_print(sh, "Switching to DHCP — applying...");
	int rc = app_net_reapply();
	if (rc) {
		shell_error(sh, "Failed to apply: %d", rc);
		return rc;
	}

	shell_print(sh, "DHCPv4 started. Use 'netcfg show' to check the acquired address.");
	return 0;
}

/* -------------------------------------------------------------------------
 * netcfg static <ip> <gw> [nm]
 * ------------------------------------------------------------------------- */

static int cmd_netcfg_static(const struct shell *sh, size_t argc, char **argv)
{
	/* argv[0] = "static", argv[1] = ip, argv[2] = gw, argv[3] = nm (opt) */
	const char *ip = argv[1];
	const char *gw = argv[2];
	const char *nm = (argc >= 4) ? argv[3] : "255.255.255.0";

	/* Validate all three before touching persistent storage */
	struct in_addr tmp;
	if (net_addr_pton(AF_INET, ip, &tmp) < 0) {
		shell_error(sh, "Invalid IP address: '%s'", ip);
		return -EINVAL;
	}
	if (net_addr_pton(AF_INET, gw, &tmp) < 0) {
		shell_error(sh, "Invalid gateway: '%s'", gw);
		return -EINVAL;
	}
	if (net_addr_pton(AF_INET, nm, &tmp) < 0) {
		shell_error(sh, "Invalid netmask: '%s'", nm);
		return -EINVAL;
	}

	/* Update in-memory state and persist immediately so app_net_apply()
	 * reads the correct values.  The auto-save hook in settings.c will
	 * also fire via NET_EVENT_IPV4_ADDR_ADD / ROUTER_ADD during reapply
	 * and save again — redundant but harmless. */
	app_net_set_ip(ip);
	app_net_set_gw(gw);
	app_net_set_nm(nm);
	app_net_set_mode("static");

	shell_print(sh, "Applying static IP %s  gw %s  nm %s ...", ip, gw, nm);
	int rc = app_net_reapply();
	if (rc) {
		shell_error(sh, "Failed to apply: %d", rc);
		return rc;
	}

	shell_print(sh, "Done. Settings persisted automatically.");
	return 0;
}

/* -------------------------------------------------------------------------
 * Command tree
 * ------------------------------------------------------------------------- */

SHELL_STATIC_SUBCMD_SET_CREATE(netcfg_cmds,
	SHELL_CMD(show, NULL,
		  "Show stored IP settings and live interface addresses",
		  cmd_netcfg_show),
	SHELL_CMD(dhcp, NULL,
		  "Switch to DHCP mode, persist and apply immediately",
		  cmd_netcfg_dhcp),
	SHELL_CMD_ARG(static, NULL,
		  "Set static IP: static <ip> <gw> [netmask]\n"
		  "  Netmask defaults to 255.255.255.0 when omitted.\n"
		  "  Example: netcfg static 192.168.1.100 192.168.1.1",
		  cmd_netcfg_static, 3, 1),
	SHELL_SUBCMD_SET_END
);

SHELL_CMD_REGISTER(netcfg, &netcfg_cmds,
		   "Network IP configuration (DHCP / static)", NULL);
