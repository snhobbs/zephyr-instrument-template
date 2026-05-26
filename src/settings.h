#ifdef __cplusplus
extern "C"
{
#endif

int app_settings_init(void);

#if defined(CONFIG_NETWORKING)
/**
 * @brief Apply network configuration loaded from settings.
 *
 * Must be called after app_settings_init() (i.e. after settings_load()).
 * Reads the stored app/net/mode key and either starts DHCPv4 or
 * configures the stored static address (app/net/ip, gw, nm).
 */
int app_net_apply(void);

/**
 * @brief Tear down the current network config and re-apply from settings.
 *
 * Stops any running DHCPv4 client, removes all unicast addresses, then
 * calls app_net_apply(). Use this after changing settings at runtime so
 * the interface transitions cleanly (e.g. static → DHCP, or new static IP).
 */
int app_net_reapply(void);

/* --- Getters (read current in-memory values) --- */
const char *app_net_get_mode(void);
const char *app_net_get_ip(void);
const char *app_net_get_gw(void);
const char *app_net_get_nm(void);

/* --- Setters (update in-memory value AND persist via settings_save_one) --- */
int app_net_set_mode(const char *mode); /* "dhcp" or "static" */
int app_net_set_ip(const char *ip);
int app_net_set_gw(const char *gw);
int app_net_set_nm(const char *nm);
#endif /* CONFIG_NETWORKING */

#ifdef __cplusplus
}
#endif
