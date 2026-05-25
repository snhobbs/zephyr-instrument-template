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
 *
 * To persist a new mode at runtime via the shell:
 *   settings write string app/net/mode dhcp
 *   settings write string app/net/mode static
 *   settings write string app/net/ip   192.168.7.2
 *   settings write string app/net/gw   192.168.7.1
 *   settings write string app/net/nm   255.255.255.0
 *
 * Or from C code:
 *   settings_save_one("app/net/mode", "static", strlen("static"));
 *   settings_save_one("app/net/ip",   "10.0.0.5", strlen("10.0.0.5"));
 */
int app_net_apply(void);
#endif

#ifdef __cplusplus
}
#endif
