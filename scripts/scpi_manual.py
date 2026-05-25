#!/usr/bin/env python3
"""
scpi_manual.py — Auto-generate the SCPI programming manual from source.

Parses ``src/scpi/scpi_commands.c`` and emits a Markdown file and/or an HTML
file.  An optional ``--serve`` flag starts a local HTTP server so you can
preview the manual in a browser without deploying firmware.

Usage
-----
    # Generate both formats in docs/
    python scripts/scpi_manual.py

    # Specify source and output explicitly
    python scripts/scpi_manual.py \\
        --source src/scpi/scpi_commands.c \\
        --out-md  docs/scpi_manual.md \\
        --out-html docs/scpi_manual.html

    # Preview in browser (default port 8000)
    python scripts/scpi_manual.py --serve

    # Serve on a custom port
    python scripts/scpi_manual.py --serve --port 9090

    # Markdown only (no HTML)
    python scripts/scpi_manual.py --no-html

    # HTML only (no Markdown)
    python scripts/scpi_manual.py --no-md
"""

from __future__ import annotations

import argparse
import http.server
import os
import re
import sys
import webbrowser
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional


# ---------------------------------------------------------------------------
# Defaults
# ---------------------------------------------------------------------------

SCRIPT_DIR = Path(__file__).parent.resolve()
PROJECT_ROOT = SCRIPT_DIR.parent
DEFAULT_SOURCE = PROJECT_ROOT / "src" / "scpi" / "scpi_commands.c"
DEFAULT_OUT_MD = PROJECT_ROOT / "docs" / "scpi_manual.md"
DEFAULT_OUT_HTML = PROJECT_ROOT / "docs" / "scpi_manual.html"

# ---------------------------------------------------------------------------
# Data model
# ---------------------------------------------------------------------------


@dataclass
class ScpiCommand:
    pattern: str
    """Raw SCPI pattern string from the source, e.g. ``MEASure:ADC:V5?``."""

    @property
    def is_query(self) -> bool:
        return self.pattern.endswith("?")

    @property
    def is_ieee(self) -> bool:
        return self.pattern.startswith("*")

    @property
    def subsystem(self) -> str:
        """Top-level subsystem prefix, e.g. ``MEASure``, ``TIMing``.

        Returns ``"IEEE"`` for IEEE 488.2 common commands and ``""`` for
        direct top-level commands with no colon.

        Handles optional-path notation: ``POWer[:ENable]`` → ``"POWer"``.
        The first ``:`` or ``[`` (whichever comes first) marks the end of
        the subsystem prefix.
        """
        if self.is_ieee:
            return "IEEE"
        # Find first delimiter: either ':' or '[' (optional-path bracket)
        colon = self.pattern.find(":")
        bracket = self.pattern.find("[")
        delimiters = [d for d in (colon, bracket) if d != -1]
        if not delimiters:
            return ""
        return self.pattern[: min(delimiters)]

    @property
    def base_pattern(self) -> str:
        """Pattern with trailing ``?`` stripped."""
        return self.pattern.rstrip("?")


@dataclass
class CommandTable:
    commands: list[ScpiCommand] = field(default_factory=list)
    company: str = "Instrument"
    model: str = "Unknown"

    def access(self, cmd: ScpiCommand) -> str:
        """Return ``'R'``, ``'W'``, or ``'RW'``."""
        base = cmd.base_pattern
        patterns = {c.pattern for c in self.commands}
        if cmd.is_query:
            return "RW" if base in patterns else "R"
        else:
            return "RW" if (base + "?") in patterns else "W"

    def subsystems(self) -> list[str]:
        """Ordered list of unique non-IEEE, non-empty subsystem names."""
        seen: list[str] = []
        for cmd in self.commands:
            s = cmd.subsystem
            if s and s != "IEEE" and s not in seen:
                seen.append(s)
        return seen

    def by_subsystem(self, subsystem: str) -> list[ScpiCommand]:
        """All commands belonging to *subsystem*."""
        return [c for c in self.commands if c.subsystem == subsystem]

    def collapsed(self, cmds: list[ScpiCommand]) -> list[ScpiCommand]:
        """Remove query rows that are part of an RW pair (setter carries RW)."""
        result = []
        for cmd in cmds:
            if cmd.is_query and self.access(cmd) == "RW":
                continue  # The setter row already shows RW
            result.append(cmd)
        return result


# ---------------------------------------------------------------------------
# Parser
# ---------------------------------------------------------------------------

# Matches:  {"pattern", ...}   or  {"pattern", ..., ...}
_DIRECT_RE = re.compile(r'\{\s*"(\*[^"]+|[A-Za-z][^"]*)"')

# Matches:  DEF_GET_COMMAND("pattern", name)
_GET_RE = re.compile(r'DEF_GET_COMMAND\(\s*"([^"]+)"')

# Matches:  DEF_SET_COMMAND("pattern", name)
_SET_RE = re.compile(r'DEF_SET_COMMAND\(\s*"([^"]+)"')

# Config string values inside the C source
_COMPANY_RE = re.compile(r'CONFIG_APP_SCPI_COMPANY\s+"([^"]+)"')
_MODEL_RE   = re.compile(r'CONFIG_APP_SCPI_BOARD_IDENTITY\s+"([^"]+)"')

# Sentinel patterns to exclude from the output
_SENTINEL_PATTERNS = {"SCPI_CMD_LIST_END", "NULL"}


def _in_table(lines: list[str], idx: int) -> bool:
    """Heuristic: return True while we are inside the scpi_commands_table[]."""
    # Scan backward for the table open brace
    depth = 0
    found_table = False
    for i in range(idx, -1, -1):
        line = lines[i]
        if "scpi_commands_table" in line and "{" in line:
            found_table = True
            break
        depth += line.count("}") - line.count("{")
        if depth > 0:
            return False  # We closed more braces than we opened going back
    return found_table


def parse_source(source: Path) -> CommandTable:
    """Parse *source* and return a :class:`CommandTable`."""
    text = source.read_text(encoding="utf-8")
    lines = text.splitlines()

    table = CommandTable()

    # Try to extract company/model from the Kconfig file in the same project.
    # The C source uses CONFIG_APP_SCPI_COMPANY / CONFIG_APP_SCPI_BOARD_IDENTITY
    # which are defined in Kconfig with default string values.
    kconfig_path = source.parent.parent.parent / "Kconfig"
    if kconfig_path.exists():
        kconfig_text = kconfig_path.read_text(encoding="utf-8")
        # Match:  default "Hobbs ElectroOptics"  under APP_SCPI_COMPANY
        company_m = re.search(
            r'config APP_SCPI_COMPANY\b.*?default\s+"([^"]+)"',
            kconfig_text, re.DOTALL
        )
        if company_m:
            table.company = company_m.group(1)
        # BOARD_IDENTITY defaults to BOARD (a symbol), not a string literal —
        # leave as placeholder unless overridden via --model.
    if m := _COMPANY_RE.search(text):
        table.company = m.group(1)
    if m := _MODEL_RE.search(text):
        table.model = m.group(1)

    # Locate the command table boundaries by scanning for the opening of
    # scpi_commands_table[] and tracking brace depth.
    table_start: Optional[int] = None
    table_end: Optional[int] = None
    depth = 0

    for i, line in enumerate(lines):
        if table_start is None:
            if re.search(r'\bscpi_commands_table\b.*\[', line) and "{" in line:
                table_start = i
                depth = line.count("{") - line.count("}")
        else:
            depth += line.count("{") - line.count("}")
            if depth <= 0:
                table_end = i
                break

    if table_start is None:
        print("WARNING: scpi_commands_table not found — parsing whole file.",
              file=sys.stderr)
        table_start, table_end = 0, len(lines) - 1

    table_text = "\n".join(lines[table_start : (table_end or len(lines)) + 1])

    seen: set[str] = set()

    def add(pattern: str) -> None:
        p = pattern.strip()
        if not p or p in _SENTINEL_PATTERNS or p.startswith("SCPI_"):
            return
        if p not in seen:
            seen.add(p)
            table.commands.append(ScpiCommand(pattern=p))

    for line in table_text.splitlines():
        # Macro-based entries (most common in this project)
        for m in _GET_RE.finditer(line):
            add(m.group(1))
        for m in _SET_RE.finditer(line):
            add(m.group(1))
        # Direct brace-initialiser entries  {"*IDN?", ..., 0}
        for m in _DIRECT_RE.finditer(line):
            pat = m.group(1)
            # Skip entries that are clearly function names, not patterns
            if re.match(r'^[A-Za-z_]+$', pat) and not pat.startswith("*"):
                continue
            add(pat)

    return table


# ---------------------------------------------------------------------------
# Markdown renderer
# ---------------------------------------------------------------------------

def _md_table(table: CommandTable, cmds: list[ScpiCommand]) -> str:
    rows = ["| Command | Access | Notes |",
            "|---------|--------|-------|"]
    for cmd in table.collapsed(cmds):
        acc = table.access(cmd)
        rows.append(f"| `{cmd.pattern}` | {acc} | |")
    return "\n".join(rows)


def render_markdown(table: CommandTable) -> str:
    parts: list[str] = []

    parts.append(
        f"# SCPI Programming Manual\n\n"
        f"**Instrument:** {table.company} {table.model}\n\n"
        "Commands are derived automatically from the firmware command table.\n\n"
        "Access key: **R** = query only, **W** = command only, **RW** = both.\n\n"
        "Optional SCPI path elements are shown in brackets, "
        "e.g. `POWer[:ENable]`.\n"
    )

    # IEEE section
    ieee = table.by_subsystem("IEEE")
    if ieee:
        parts.append(f"\n## IEEE 488.2 Common Commands\n\n{_md_table(table, ieee)}\n")

    # Subsystem sections
    for sys in table.subsystems():
        cmds = table.by_subsystem(sys)
        parts.append(f"\n## {sys}\n\n{_md_table(table, cmds)}\n")

    # Direct / top-level
    direct = table.by_subsystem("")
    if direct:
        parts.append(f"\n## Direct Commands\n\n{_md_table(table, direct)}\n")

    return "".join(parts)


# ---------------------------------------------------------------------------
# HTML renderer
# ---------------------------------------------------------------------------

_HTML_CSS = """\
body{font-family:system-ui,sans-serif;max-width:960px;margin:2rem auto;
  padding:0 1rem;color:#1a1a2e;background:#f8f9fa}
h1{color:#1a3a5c;border-bottom:3px solid #2e86c1;padding-bottom:.4rem}
h2{color:#1a3a5c;margin-top:2rem;border-bottom:1px solid #aed6f1;padding-bottom:.3rem}
table{border-collapse:collapse;width:100%;margin-bottom:1.5rem}
th,td{border:1px solid #bdc3c7;padding:.45rem .8rem;text-align:left;font-size:.92rem}
th{background:#2e86c1;color:#fff;font-weight:600}
tr:nth-child(even){background:#eaf4fb}
code{background:#eee;padding:.1em .35em;border-radius:3px;
  font-family:'Courier New',monospace;font-size:.9em}
.r{display:inline-block;padding:.15em .5em;border-radius:3px;font-size:.78em;
  font-weight:700;background:#2980b9;color:#fff}
.w{display:inline-block;padding:.15em .5em;border-radius:3px;font-size:.78em;
  font-weight:700;background:#e67e22;color:#fff}
.rw{display:inline-block;padding:.15em .5em;border-radius:3px;font-size:.78em;
  font-weight:700;background:#27ae60;color:#fff}
footer{margin-top:3rem;font-size:.8rem;color:#7f8c8d;text-align:center}
"""


def _badge(acc: str) -> str:
    cls = {"R": "r", "W": "w", "RW": "rw"}.get(acc, "r")
    return f'<span class="{cls}">{acc}</span>'


def _html_table(table: CommandTable, cmds: list[ScpiCommand]) -> str:
    rows = [
        "<table>",
        "<thead><tr><th>Command</th><th>Access</th><th>Notes</th></tr></thead>",
        "<tbody>",
    ]
    for cmd in table.collapsed(cmds):
        acc = table.access(cmd)
        rows.append(
            f"<tr><td><code>{cmd.pattern}</code></td>"
            f"<td>{_badge(acc)}</td><td></td></tr>"
        )
    rows.append("</tbody></table>")
    return "\n".join(rows)


def render_html(table: CommandTable) -> str:
    parts: list[str] = []

    parts.append(
        f"<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n"
        f'<meta charset="UTF-8">\n'
        f'<meta name="viewport" content="width=device-width,initial-scale=1">\n'
        f"<title>SCPI Programming Manual — {table.company} {table.model}</title>\n"
        f"<style>\n{_HTML_CSS}</style>\n</head>\n<body>\n"
        f"<h1>SCPI Programming Manual</h1>\n"
        f"<p><strong>Instrument:</strong> {table.company} {table.model}</p>\n"
        f"<p>Commands are derived automatically from the firmware command table. "
        f'{_badge("R")} = query only&nbsp; '
        f'{_badge("W")} = command only&nbsp; '
        f'{_badge("RW")} = both directions.</p>\n'
        f"<p>Optional SCPI path elements are shown in brackets, "
        f"e.g. <code>POWer[:ENable]</code>.</p>\n"
    )

    ieee = table.by_subsystem("IEEE")
    if ieee:
        parts.append(f"<h2>IEEE 488.2 Common Commands</h2>\n{_html_table(table, ieee)}\n")

    for sys in table.subsystems():
        cmds = table.by_subsystem(sys)
        parts.append(f"<h2>{sys}</h2>\n{_html_table(table, cmds)}\n")

    direct = table.by_subsystem("")
    if direct:
        parts.append(f"<h2>Direct Commands</h2>\n{_html_table(table, direct)}\n")

    parts.append(
        "<footer>Generated by scripts/scpi_manual.py — "
        "command table parsed from firmware source.</footer>\n"
        "</body>\n</html>\n"
    )

    return "".join(parts)


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--source", "-s",
        type=Path,
        default=DEFAULT_SOURCE,
        help=f"Path to scpi_commands.c (default: {DEFAULT_SOURCE})",
    )
    parser.add_argument(
        "--out-md",
        type=Path,
        default=DEFAULT_OUT_MD,
        help=f"Output Markdown file (default: {DEFAULT_OUT_MD})",
    )
    parser.add_argument(
        "--out-html",
        type=Path,
        default=DEFAULT_OUT_HTML,
        help=f"Output HTML file (default: {DEFAULT_OUT_HTML})",
    )
    parser.add_argument(
        "--no-md",
        action="store_true",
        help="Skip Markdown output",
    )
    parser.add_argument(
        "--no-html",
        action="store_true",
        help="Skip HTML output",
    )
    parser.add_argument(
        "--serve",
        action="store_true",
        help="Serve the HTML file via a local HTTP server after generation",
    )
    parser.add_argument(
        "--port", "-p",
        type=int,
        default=8000,
        help="Port for --serve (default: 8000)",
    )
    parser.add_argument(
        "--no-browser",
        action="store_true",
        help="Do not open the browser automatically when using --serve",
    )
    parser.add_argument(
        "--company",
        default=None,
        help="Instrument manufacturer name (overrides CONFIG_APP_SCPI_COMPANY)",
    )
    parser.add_argument(
        "--model",
        default=None,
        help="Instrument model string (overrides CONFIG_APP_SCPI_BOARD_IDENTITY)",
    )

    args = parser.parse_args()

    # --- Parse ---
    source: Path = args.source
    if not source.exists():
        print(f"ERROR: source file not found: {source}", file=sys.stderr)
        return 1

    print(f"Parsing {source} …")
    table = parse_source(source)
    if args.company:
        table.company = args.company
    if args.model:
        table.model = args.model
    print(f"  Found {len(table.commands)} command entries in {len(table.subsystems()) + 2} groups.")

    # --- Generate ---
    md_text   = render_markdown(table)
    html_text = render_html(table)

    if not args.no_md:
        args.out_md.parent.mkdir(parents=True, exist_ok=True)
        args.out_md.write_text(md_text, encoding="utf-8")
        print(f"  Markdown → {args.out_md}  ({len(md_text):,} bytes)")

    if not args.no_html:
        args.out_html.parent.mkdir(parents=True, exist_ok=True)
        args.out_html.write_text(html_text, encoding="utf-8")
        print(f"  HTML     → {args.out_html}  ({len(html_text):,} bytes)")

    # --- Serve ---
    if args.serve:
        if args.no_html:
            print("ERROR: --serve requires HTML output (remove --no-html).", file=sys.stderr)
            return 1

        serve_dir = args.out_html.parent.resolve()
        serve_file = args.out_html.name
        url = f"http://localhost:{args.port}/{serve_file}"

        print(f"\nServing {serve_dir} at {url}")
        print("Press Ctrl+C to stop.\n")

        if not args.no_browser:
            webbrowser.open(url)

        os.chdir(serve_dir)
        handler = http.server.SimpleHTTPRequestHandler
        handler.log_message = lambda *a: None  # type: ignore[method-assign]
        with http.server.HTTPServer(("", args.port), handler) as httpd:
            try:
                httpd.serve_forever()
            except KeyboardInterrupt:
                print("\nServer stopped.")

    return 0


if __name__ == "__main__":
    sys.exit(main())
