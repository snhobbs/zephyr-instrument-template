/*
 * Copyright (c) 2025 ElectroOptical Innovations. All Rights Reserved.
 * scpi_help.c
 *
 * Auto-generated SCPI programming manual.
 *
 * Content is derived at runtime from g_scpi_commands_table so it always
 * reflects the actual commands compiled into the firmware.
 *
 * Structure
 * + Buffer helpers
 * + Pattern analysis helpers
 * + Markdown generator
 * + HTML generator
 * + Shell command
 */

#include "scpi_help.h"
#include "scpi_commands.h"

#include <scpi/scpi.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef CONFIG_SHELL
#include <zephyr/shell/shell.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Buffer helpers
 * ========================================================================= */

/** Safe printf into a growing buffer; returns updated position. */
static size_t buf_appendf(char *buf, size_t buflen, size_t pos, const char *fmt, ...)
{
	if (pos + 1 >= buflen) {
		return pos;
	}
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(buf + pos, buflen - pos, fmt, ap);
	va_end(ap);
	if (n > 0) {
		pos += (size_t)n < (buflen - pos) ? (size_t)n : (buflen - pos - 1);
	}
	return pos;
}

/** Append a literal string. */
static size_t buf_append(char *buf, size_t buflen, size_t pos, const char *s)
{
	return buf_appendf(buf, buflen, pos, "%s", s);
}

/* =========================================================================
 * Pattern analysis helpers
 * ========================================================================= */

/** True if the pattern is NULL or the end-of-list sentinel. */
static bool is_sentinel(const char *pattern)
{
	return pattern == NULL;
}

/** True if this is an IEEE 488.2 common command (starts with '*'). */
static bool is_ieee(const char *pattern)
{
	return pattern != NULL && pattern[0] == '*';
}

/** True if the pattern represents a query (ends with '?'). */
static bool is_query(const char *pattern)
{
	if (pattern == NULL) {
		return false;
	}
	size_t len = strlen(pattern);
	return len > 0 && pattern[len - 1] == '?';
}

/**
 * @brief Extract the top-level subsystem prefix into @p out.
 *
 * The "subsystem" is the portion of the SCPI keyword before the first ':'
 * (ignoring optional-path brackets).  For IEEE commands ("*xxx") the
 * subsystem is "IEEE".  For direct top-level commands with no colon the
 * subsystem is "" (empty string → "Direct" group).
 *
 * @param pattern  SCPI command pattern.
 * @param out      Buffer to receive the NUL-terminated subsystem string.
 * @param outlen   Size of @p out.
 */
static void get_subsystem(const char *pattern, char *out, size_t outlen)
{
	if (outlen == 0) {
		return;
	}
	out[0] = '\0';

	if (is_sentinel(pattern)) {
		return;
	}
	if (is_ieee(pattern)) {
		strncpy(out, "IEEE", outlen - 1);
		out[outlen - 1] = '\0';
		return;
	}

	/* Find first ':' — the subsystem is everything before it. */
	const char *colon = strchr(pattern, ':');
	if (colon == NULL) {
		/* No colon — direct top-level command. */
		return;
	}
	size_t len = (size_t)(colon - pattern);
	if (len >= outlen) {
		len = outlen - 1;
	}
	memcpy(out, pattern, len);
	out[len] = '\0';
}

/**
 * @brief Determine the access type for a pattern.
 *
 * Scans the full command table to decide R / W / RW:
 *  - Pattern ends with '?'   → this entry is the query half.
 *  - Counterpart without '?' exists in the table → RW pair, mark query as R.
 *  - Pattern does not end with '?' and no matching query exists → W only.
 *
 * Returns one of: "R", "W", "RW"
 */
static const char *access_type(const char *pattern)
{
	if (is_sentinel(pattern)) {
		return "?";
	}

	if (is_query(pattern)) {
		/* Look for a setter counterpart (same pattern without '?'). */
		size_t len = strlen(pattern);
		char base[64];
		if (len == 0 || len - 1 >= sizeof(base)) {
			return "R";
		}
		memcpy(base, pattern, len - 1);
		base[len - 1] = '\0';

		for (size_t i = 0; !is_sentinel(g_scpi_commands_table[i].pattern); i++) {
			if (strcmp(g_scpi_commands_table[i].pattern, base) == 0) {
				return "RW";
			}
		}
		return "R";
	} else {
		/* Setter — look for a query counterpart. */
		size_t len = strlen(pattern);
		char query[66];
		if (len + 2 > sizeof(query)) {
			return "W";
		}
		memcpy(query, pattern, len);
		query[len] = '?';
		query[len + 1] = '\0';

		for (size_t i = 0; !is_sentinel(g_scpi_commands_table[i].pattern); i++) {
			if (strcmp(g_scpi_commands_table[i].pattern, query) == 0) {
				return "RW";
			}
		}
		return "W";
	}
}

/* =========================================================================
 * Markdown generator
 * ========================================================================= */

/*
 * Emit one Markdown section for all commands whose subsystem matches @p sys.
 * RW pairs are collapsed: the setter row is emitted with access "RW";
 * the corresponding query row is skipped (to avoid duplication).
 */
static size_t md_emit_section(char *buf, size_t buflen, size_t pos,
			      const char *section_title, const char *sys_filter)
{
	/* Table header */
	pos = buf_appendf(buf, buflen, pos,
			  "## %s\n\n"
			  "| Command | Access | Notes |\n"
			  "|---------|--------|-------|\n",
			  section_title);

	for (size_t i = 0; !is_sentinel(g_scpi_commands_table[i].pattern); i++) {
		const char *pat = g_scpi_commands_table[i].pattern;
		char sys[32];
		get_subsystem(pat, sys, sizeof(sys));

		if (strcmp(sys, sys_filter) != 0) {
			continue;
		}

		const char *acc = access_type(pat);

		/* Skip queries that are part of an RW pair — the setter row
		 * already carries the "RW" badge. */
		if (is_query(pat) && strcmp(acc, "RW") == 0) {
			continue;
		}

		/* For RW pairs, strip the trailing '?' from the query-only
		 * entries (they are skipped above) and show the base pattern
		 * which represents both directions. */
		pos = buf_appendf(buf, buflen, pos,
				  "| `%s` | %s | |\n", pat, acc);
	}
	pos = buf_append(buf, buflen, pos, "\n");
	return pos;
}

size_t scpi_help_markdown(char *buf, size_t buflen)
{
	if (buf == NULL || buflen == 0) {
		return 0;
	}
	buf[0] = '\0';
	size_t pos = 0;

	/* ---- Title ---- */
	pos = buf_appendf(buf, buflen, pos,
			  "# SCPI Programming Manual\n\n"
			  "**Instrument:** %s %s\n\n"
			  "Commands are derived automatically from the firmware "
			  "command table.\n\n"
			  "Access key: **R** = query only, **W** = command only, "
			  "**RW** = both.\n\n"
			  "Optional SCPI path elements are shown in brackets, "
			  "e.g. `POWer[:ENable]`.\n\n",
			  COMPANY, BOARD_IDENTITY);

	/* ---- IEEE 488.2 section ---- */
	pos = md_emit_section(buf, buflen, pos, "IEEE 488.2 Common Commands", "IEEE");

	/* ---- Subsystem sections — collect unique subsystems ---- */
	/* We do a simple O(n²) scan over the table since n < 200. */
	char seen[16][32]; /* at most 16 distinct subsystems */
	size_t nseen = 0;

	for (size_t i = 0; !is_sentinel(g_scpi_commands_table[i].pattern); i++) {
		const char *pat = g_scpi_commands_table[i].pattern;
		if (is_ieee(pat)) {
			continue;
		}
		char sys[32];
		get_subsystem(pat, sys, sizeof(sys));
		if (sys[0] == '\0') {
			continue; /* direct — handled separately */
		}

		bool already = false;
		for (size_t j = 0; j < nseen; j++) {
			if (strcmp(seen[j], sys) == 0) {
				already = true;
				break;
			}
		}
		if (!already && nseen < 16) {
			strncpy(seen[nseen], sys, sizeof(seen[nseen]) - 1);
			seen[nseen][sizeof(seen[nseen]) - 1] = '\0';
			nseen++;
		}
	}

	for (size_t s = 0; s < nseen; s++) {
		pos = md_emit_section(buf, buflen, pos, seen[s], seen[s]);
	}

	/* ---- Direct / top-level commands ---- */
	pos = md_emit_section(buf, buflen, pos, "Direct Commands", "");

	buf[pos] = '\0';
	return pos;
}

/* =========================================================================
 * HTML generator
 * ========================================================================= */

static const char HTML_HEAD[] =
	"<!DOCTYPE html>\n"
	"<html lang=\"en\">\n"
	"<head>\n"
	"<meta charset=\"UTF-8\">\n"
	"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
	"<title>SCPI Programming Manual</title>\n"
	"<style>\n"
	"body{font-family:system-ui,sans-serif;max-width:960px;margin:2rem auto;"
	"padding:0 1rem;color:#1a1a2e;background:#f8f9fa}\n"
	"h1{color:#1a3a5c;border-bottom:3px solid #2e86c1;padding-bottom:.4rem}\n"
	"h2{color:#1a3a5c;margin-top:2rem;border-bottom:1px solid #aed6f1;"
	"padding-bottom:.3rem}\n"
	"table{border-collapse:collapse;width:100%;margin-bottom:1.5rem}\n"
	"th,td{border:1px solid #bdc3c7;padding:.45rem .8rem;text-align:left;"
	"font-size:.92rem}\n"
	"th{background:#2e86c1;color:#fff;font-weight:600}\n"
	"tr:nth-child(even){background:#eaf4fb}\n"
	"code{background:#eee;padding:.1em .35em;border-radius:3px;"
	"font-family:'Courier New',monospace;font-size:.9em}\n"
	".r{display:inline-block;padding:.15em .5em;border-radius:3px;font-size:.78em;"
	"font-weight:700;background:#2980b9;color:#fff}\n"
	".w{display:inline-block;padding:.15em .5em;border-radius:3px;font-size:.78em;"
	"font-weight:700;background:#e67e22;color:#fff}\n"
	".rw{display:inline-block;padding:.15em .5em;border-radius:3px;font-size:.78em;"
	"font-weight:700;background:#27ae60;color:#fff}\n"
	"footer{margin-top:3rem;font-size:.8rem;color:#7f8c8d;text-align:center}\n"
	"</style>\n"
	"</head>\n"
	"<body>\n";

static const char HTML_FOOT[] =
	"<footer>Generated by firmware — command table auto-extracted at runtime."
	"</footer>\n"
	"</body>\n"
	"</html>\n";

static size_t html_emit_section(char *buf, size_t buflen, size_t pos,
				const char *title, const char *sys_filter)
{
	pos = buf_appendf(buf, buflen, pos,
			  "<h2>%s</h2>\n"
			  "<table>\n"
			  "<thead><tr>"
			  "<th>Command</th>"
			  "<th>Access</th>"
			  "<th>Notes</th>"
			  "</tr></thead>\n"
			  "<tbody>\n",
			  title);

	for (size_t i = 0; !is_sentinel(g_scpi_commands_table[i].pattern); i++) {
		const char *pat = g_scpi_commands_table[i].pattern;
		char sys[32];
		get_subsystem(pat, sys, sizeof(sys));

		if (strcmp(sys, sys_filter) != 0) {
			continue;
		}

		const char *acc = access_type(pat);

		/* Collapse RW pairs — skip the query row */
		if (is_query(pat) && strcmp(acc, "RW") == 0) {
			continue;
		}

		/* Badge class */
		const char *badge_class = "r";
		if (strcmp(acc, "W") == 0) {
			badge_class = "w";
		} else if (strcmp(acc, "RW") == 0) {
			badge_class = "rw";
		}

		pos = buf_appendf(buf, buflen, pos,
				  "<tr><td><code>%s</code></td>"
				  "<td><span class=\"%s\">%s</span></td>"
				  "<td></td></tr>\n",
				  pat, badge_class, acc);
	}

	pos = buf_append(buf, buflen, pos, "</tbody>\n</table>\n");
	return pos;
}

size_t scpi_help_html(char *buf, size_t buflen)
{
	if (buf == NULL || buflen == 0) {
		return 0;
	}
	buf[0] = '\0';
	size_t pos = 0;

	pos = buf_append(buf, buflen, pos, HTML_HEAD);

	pos = buf_appendf(buf, buflen, pos,
			  "<h1>SCPI Programming Manual</h1>\n"
			  "<p><strong>Instrument:</strong> %s %s</p>\n"
			  "<p>Commands are derived automatically from the firmware "
			  "command table. "
			  "<span class=\"r\">R</span> = query only&nbsp; "
			  "<span class=\"w\">W</span> = command only&nbsp; "
			  "<span class=\"rw\">RW</span> = both directions.</p>\n"
			  "<p>Optional SCPI path elements are shown in brackets, "
			  "e.g. <code>POWer[:ENable]</code>.</p>\n",
			  COMPANY, BOARD_IDENTITY);

	/* IEEE section */
	pos = html_emit_section(buf, buflen, pos, "IEEE 488.2 Common Commands", "IEEE");

	/* Subsystem sections */
	char seen[16][32];
	size_t nseen = 0;

	for (size_t i = 0; !is_sentinel(g_scpi_commands_table[i].pattern); i++) {
		const char *pat = g_scpi_commands_table[i].pattern;
		if (is_ieee(pat)) {
			continue;
		}
		char sys[32];
		get_subsystem(pat, sys, sizeof(sys));
		if (sys[0] == '\0') {
			continue;
		}

		bool already = false;
		for (size_t j = 0; j < nseen; j++) {
			if (strcmp(seen[j], sys) == 0) {
				already = true;
				break;
			}
		}
		if (!already && nseen < 16) {
			strncpy(seen[nseen], sys, sizeof(seen[nseen]) - 1);
			seen[nseen][sizeof(seen[nseen]) - 1] = '\0';
			nseen++;
		}
	}

	for (size_t s = 0; s < nseen; s++) {
		pos = html_emit_section(buf, buflen, pos, seen[s], seen[s]);
	}

	/* Direct commands */
	pos = html_emit_section(buf, buflen, pos, "Direct Commands", "");

	pos = buf_append(buf, buflen, pos, HTML_FOOT);

	buf[pos] = '\0';
	return pos;
}

/* =========================================================================
 * Zephyr shell command: scpi_manual
 * ========================================================================= */

#ifdef CONFIG_SHELL

/* Stack-allocated to avoid a permanent static buffer — the shell runs in its
 * own thread so a 6 KB stack buffer is fine for most configurations. */
#define SHELL_BUF_SIZE CONFIG_APP_SCPI_HELP_BUF_SIZE

static int cmd_scpi_manual(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	static char buf[SHELL_BUF_SIZE];
	size_t len = scpi_help_markdown(buf, sizeof(buf));

	/* Print in chunks so we don't overflow the shell TX ring buffer. */
#define CHUNK 256
	for (size_t off = 0; off < len; off += CHUNK) {
		size_t chunk = len - off;
		if (chunk > CHUNK) {
			chunk = CHUNK;
		}
		shell_fprintf(sh, SHELL_NORMAL, "%.*s", (int)chunk, buf + off);
	}
	shell_fprintf(sh, SHELL_NORMAL, "\n");
	return 0;
}

SHELL_CMD_REGISTER(scpi_manual, NULL,
		   "Print SCPI programming manual as Markdown",
		   cmd_scpi_manual);

#endif /* CONFIG_SHELL */

#ifdef __cplusplus
}
#endif
