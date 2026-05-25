/*
 * Copyright (c) 2025 ElectroOptical Innovations. All Rights Reserved.
 * scpi_help.h
 *
 * Runtime SCPI programming-manual generator.
 *
 * Both functions iterate the global scpi_commands_table and render every
 * command into the caller-supplied buffer.  The output is NUL-terminated.
 *
 * The same content is used by:
 *   - the "scpi_manual" Zephyr shell command  (Markdown)
 *   - the device HTTP server GET /            (HTML)
 *   - the device HTTP server GET /scpi.md     (Markdown)
 */

#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Write the SCPI command table as Markdown to @p buf.
 *
 * Commands are grouped by subsystem (IEEE 488.2, then alphabetical subsystem
 * prefixes, then top-level direct commands).  Each group is a Markdown
 * level-2 heading with a pipe table.
 *
 * @param buf    Caller-allocated output buffer.
 * @param buflen Size of @p buf in bytes.
 * @return Number of bytes written, excluding the NUL terminator.
 *         If the buffer was too small the output is truncated but still
 *         NUL-terminated.
 */
size_t scpi_help_markdown(char *buf, size_t buflen);

/**
 * @brief Write the SCPI command table as a self-contained HTML page to @p buf.
 *
 * @param buf    Caller-allocated output buffer.
 * @param buflen Size of @p buf in bytes.
 * @return Number of bytes written, excluding the NUL terminator.
 */
size_t scpi_help_html(char *buf, size_t buflen);

#ifdef __cplusplus
}
#endif
