/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * SNTP time synchronisation — sets CLOCK_REALTIME from pool.ntp.org once the
 * network is ready.  Call time_sync_sntp() after the network has an IP.
 */

#ifndef APP_TIME_SYNC_H
#define APP_TIME_SYNC_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Query the configured NTP server and set CLOCK_REALTIME.
 *
 * Retries indefinitely (with CONFIG_APP_TIME_SYNC_RETRY_DELAY_MS between
 * attempts) until a valid response is received.  Returns only after the clock
 * has been set.
 */
void time_sync_sntp(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_TIME_SYNC_H */
