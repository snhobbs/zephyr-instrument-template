/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * SNTP one-shot time sync.  Queries CONFIG_APP_TIME_SYNC_SERVER, sets
 * CLOCK_REALTIME, and returns.  Retries on failure so transient DNS/network
 * hiccups at boot don't leave the clock at 1970.
 */

#include "time_sync.h"

#include <time.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/sntp.h>

LOG_MODULE_REGISTER(time_sync, LOG_LEVEL_INF);

void time_sync_sntp(void)
{
	struct sntp_time ts;
	int ret;

	for (;;) {
		ret = sntp_simple(CONFIG_APP_TIME_SYNC_SERVER,
				  CONFIG_APP_TIME_SYNC_TIMEOUT_MS, &ts);
		if (ret == 0) {
			break;
		}
		LOG_WRN("SNTP query failed (%d), retrying in %d ms", ret,
			CONFIG_APP_TIME_SYNC_RETRY_DELAY_MS);
		k_sleep(K_MSEC(CONFIG_APP_TIME_SYNC_RETRY_DELAY_MS));
	}

	struct timespec tp = {
		.tv_sec  = (time_t)ts.seconds,
		.tv_nsec = 0,
	};

	ret = clock_settime(CLOCK_REALTIME, &tp);
	if (ret != 0) {
		LOG_ERR("clock_settime failed: %d", ret);
		return;
	}

	/* Log the synced time in a human-readable form. */
	struct tm now;
	gmtime_r(&tp.tv_sec, &now);
	LOG_INF("Time synced: %04d-%02d-%02d %02d:%02d:%02d UTC",
		now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
		now.tm_hour, now.tm_min, now.tm_sec);
}
