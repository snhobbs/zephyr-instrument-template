/*
 * Copyright (c) 2025 ElectroOptical Innovations. All Rights Reserved.
 * http_server.h
 *
 * Device HTTP server — serves the SCPI programming manual.
 *
 * Endpoints:
 *   GET /         → HTML page (text/html; charset=utf-8)
 *   GET /scpi.md  → Markdown plain text (text/markdown; charset=utf-8)
 *
 * The server is built on Zephyr's CONFIG_HTTP_SERVER subsystem and runs in
 * its own managed thread — no explicit thread creation is needed.
 *
 * Call start_http_server() once from main() after the network interface is
 * ready.
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start the SCPI help HTTP server.
 *
 * Pre-generates the HTML and Markdown content from the firmware command table,
 * then calls http_server_start() to begin accepting connections on
 * CONFIG_APP_HTTP_PORT (default 8080).
 *
 * Safe to call multiple times — subsequent calls are no-ops.
 */
void start_http_server(void);

#ifdef __cplusplus
}
#endif
