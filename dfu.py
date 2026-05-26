#!/usr/bin/env python3
"""dfu.py — OTA firmware update via mcumgr (serial or UDP/IP).

Requires:
  pip install click
  go install github.com/apache/mynewt-mcumgr-cli/mcumgr@latest
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import click

# ---------------------------------------------------------------------------
# Defaults
# ---------------------------------------------------------------------------

DEFAULT_HOST = "zephyr-instrument.local"
DEFAULT_PORT = 1337
DEFAULT_BAUD = 115200

# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

MCUMGR = os.environ.get("MCUMGR", "mcumgr")


def _require_mcumgr() -> None:
    if shutil.which(MCUMGR) is None:
        raise click.ClickException(
            f"'{MCUMGR}' not found.\n"
            "  Install: go install github.com/apache/mynewt-mcumgr-cli/mcumgr@latest"
        )


def _find_signed_bin() -> Path:
    """Walk ../build looking for the newest zephyr.signed.bin."""
    script_dir = Path(__file__).resolve().parent
    build_dir = script_dir.parent / "build"
    candidates = sorted(
        build_dir.rglob("zephyr.signed.bin"),
        key=lambda p: p.stat().st_mtime,
        reverse=True,
    )
    if not candidates:
        raise click.ClickException(
            f"No zephyr.signed.bin found under {build_dir}.\n"
            "  Build with sysbuild (MCUboot) first:\n"
            "    west build --sysbuild zephyr-instrument-template\n"
            "  Or pass the image explicitly with --image."
        )
    return candidates[0]


def _run(args: list[str], *, capture: bool = False) -> str:
    """Run a command, streaming output unless capture=True."""
    if capture:
        result = subprocess.run(args, capture_output=True, text=True)
        if result.returncode != 0:
            raise click.ClickException(
                f"Command failed: {' '.join(args)}\n{result.stderr.strip()}"
            )
        return result.stdout
    else:
        result = subprocess.run(args)
        if result.returncode != 0:
            raise click.ClickException(f"Command failed: {' '.join(args)}")
        return ""


def _extract_slot1_hash(image_list_output: str) -> str | None:
    """Parse 'mcumgr image list' output and return the slot-1 hash."""
    in_slot1 = False
    for line in image_list_output.splitlines():
        if re.search(r"slot\s*[=:]\s*1", line):
            in_slot1 = True
        if in_slot1 and "hash:" in line:
            parts = line.split()
            idx = next((i for i, p in enumerate(parts) if "hash" in p), None)
            if idx is not None and idx + 1 < len(parts):
                return parts[idx + 1]
    return None


def _step(n: int, total: int, label: str) -> None:
    click.echo(f"\n── {n}/{total}  {label} {'─' * max(0, 38 - len(label))}")


def _run_dfu(conntype: str, connstring: str, image: Path) -> None:
    """Shared upload → list → test → reset flow."""
    base_cmd = [MCUMGR, "--conntype", conntype, "--connstring", connstring]
    total = 5 if conntype == "serial" else 4

    # ── Ping (serial only) ─────────────────────────────────────────────────
    if conntype == "serial":
        _step(1, total, "Ping device")
        result = subprocess.run(base_cmd + ["echo", "hello"], capture_output=True)
        if result.returncode != 0:
            click.secho(
                "  warning: ping failed — device may not be in SMP mode yet.\n"
                "           Continuing anyway; upload will fail if unreachable.",
                fg="yellow",
            )
        else:
            click.secho("  ok", fg="green")
        step_offset = 1
    else:
        step_offset = 0

    # ── Upload ─────────────────────────────────────────────────────────────
    _step(1 + step_offset, total, "Uploading image")
    _run(base_cmd + ["image", "upload", "-e", str(image)])

    # ── Image list ─────────────────────────────────────────────────────────
    _step(2 + step_offset, total, "Image list")
    img_list = _run(base_cmd + ["image", "list"], capture=True)
    click.echo(img_list.rstrip())

    # ── Test mark ──────────────────────────────────────────────────────────
    hash_val = _extract_slot1_hash(img_list)
    _step(3 + step_offset, total, "Marking slot 1 for test")
    if hash_val:
        click.echo(f"  Hash: {hash_val}")
        _run(base_cmd + ["image", "test", hash_val])
    else:
        click.secho(
            "  warning: slot 1 hash not found; skipping explicit test mark.\n"
            "           MCUboot will auto-confirm if BOOT_UPGRADE_ONLY=y.",
            fg="yellow",
        )

    # ── Reset ──────────────────────────────────────────────────────────────
    _step(4 + step_offset, total, "Resetting device")
    _run(base_cmd + ["reset"])

    # ── Done ───────────────────────────────────────────────────────────────
    click.echo()
    click.secho("✓  Done. MCUboot will boot and run the new image.", fg="green")
    click.echo()
    click.echo(
        "   If CONFIG_BOOT_UPGRADE_ONLY is not set, confirm the image after reboot\n"
        "   to prevent rollback:\n\n"
        f"     {MCUMGR} --conntype {conntype} --connstring {connstring} image confirm"
    )


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


@click.group()
def cli() -> None:
    """OTA firmware update via mcumgr — serial or UDP/IP transport."""


# ── serial ─────────────────────────────────────────────────────────────────


@cli.command()
@click.argument("port", required=False)
@click.option(
    "--baud", "-b", default=DEFAULT_BAUD, show_default=True, help="UART baud rate."
)
@click.option(
    "--image",
    "-i",
    "image_path",
    type=click.Path(exists=True, path_type=Path),
    help="Path to zephyr.signed.bin (auto-detected if omitted).",
)
def serial(port: str | None, baud: int, image_path: Path | None) -> None:
    """Flash over UART/shell-SMP (CONFIG_MCUMGR_TRANSPORT_SHELL=y).

    PORT defaults to auto-detected shell port (SMP ping probe across ACM*).
    When auto-detection fails it falls back to ACM1, which is the shell port
    by convention for this project (3 CDC-ACM devices):

    \b
      ACM0  console / log output   (zephyr,console)
      ACM1  shell + SMP/mcumgr     (zephyr,shell-uart)  ← DFU port
      ACM2  SCPI serial            (scpi-serial)

    \b
    Examples:
      dfu.py serial
      dfu.py serial /dev/ttyACM1
      dfu.py serial /dev/ttyACM1 --baud 115200
      dfu.py serial /dev/ttyACM1 --image build/.../zephyr.signed.bin
    """
    _require_mcumgr()

    # Resolve port
    if port is None:
        candidates = sorted(
            list(Path("/dev").glob("ttyACM*")) + list(Path("/dev").glob("ttyUSB*"))
        )
        if not candidates:
            raise click.ClickException(
                "No serial port found. Pass PORT explicitly.\n"
                "  e.g.  dfu.py serial /dev/ttyACM1\n\n"
                "  Port mapping for this project (3 CDC-ACM devices):\n"
                "    ACM0 = console / log output   (zephyr,console)\n"
                "    ACM1 = shell + SMP/mcumgr     (zephyr,shell-uart)  ← use this\n"
                "    ACM2 = SCPI serial             (scpi-serial)"
            )
        # Probe each candidate with an SMP echo to find the shell port.
        # ACM0 is the console (log output) and will not respond to SMP.
        probed = None
        base_probe = [MCUMGR, "--conntype", "serial"]
        for candidate in candidates:
            cs = f"{candidate},baud={baud}"
            result = subprocess.run(
                base_probe + ["--connstring", cs, "echo", "probe"],
                capture_output=True,
                timeout=3,
            )
            if result.returncode == 0:
                probed = str(candidate)
                break
        if probed:
            port = probed
            click.echo(f"note: auto-selected shell port {port} (pass explicitly to override)")
        else:
            # Fall back by name: prefer /dev/ttyACM1 (the shell port by convention).
            # Index-based fallback (candidates[1]) is wrong when ACM1 is absent and
            # ACM0 + ACM2 enumerate — candidates[1] would be the SCPI port (ACM2).
            acm1 = Path("/dev/ttyACM1")
            if acm1 in candidates:
                port = str(acm1)
            else:
                port = str(candidates[0])
            click.secho(
                f"  warning: SMP ping failed on all ports; defaulting to {port}.\n"
                "           Pass PORT explicitly if this is wrong.\n"
                "           For this project the shell/SMP port is usually ACM1.",
                fg="yellow",
            )
    elif not Path(port).is_char_device():
        raise click.ClickException(f"'{port}' is not a character device.")

    connstring = f"{port},baud={baud}"

    # Resolve image
    image = image_path or _find_signed_bin()

    click.echo("╔══════════════════════════════════════╗")
    click.echo("║       MCUmgr Serial Shell DFU        ║")
    click.echo("╚══════════════════════════════════════╝")
    click.echo(f"  Port   : {port} @ {baud} baud")
    click.echo(f"  Image  : {image}")
    click.echo(f"  Size   : {image.stat().st_size / 1024:.1f} KiB")

    _run_dfu("serial", connstring, image)


# ── ip ─────────────────────────────────────────────────────────────────────


@cli.command()
@click.argument("host", required=False)
@click.option(
    "--port",
    "-p",
    default=DEFAULT_PORT,
    show_default=True,
    help="UDP port (ignored if HOST already contains a port).",
)
@click.option(
    "--image",
    "-i",
    "image_path",
    type=click.Path(exists=True, path_type=Path),
    help="Path to zephyr.signed.bin (auto-detected if omitted).",
)
def ip(host: str | None, port: int, image_path: Path | None) -> None:
    """Flash over UDP/SMP (CONFIG_MCUMGR_TRANSPORT_UDP=y).

    HOST may include a port suffix (e.g. 10.0.0.1:1337).  Defaults to
    zephyr-instrument.local:1337.

    The device advertises _mcumgr._tcp.local via mDNS — discoverable with:
      avahi-browse -r _mcumgr._tcp

    \b
    Examples:
      dfu.py ip
      dfu.py ip 10.23.23.238
      dfu.py ip 10.23.23.238:1337
      dfu.py ip zephyr.local --image build/.../zephyr.signed.bin
    """
    _require_mcumgr()

    # Parse optional host:port
    resolved_host = host or DEFAULT_HOST
    if ":" in resolved_host:
        resolved_host, port_str = resolved_host.rsplit(":", 1)
        port = int(port_str)

    connstring = f"{resolved_host}:{port}"

    # Resolve image
    image = image_path or _find_signed_bin()

    click.echo("╔══════════════════════════════════════╗")
    click.echo("║         MCUmgr UDP Shell DFU         ║")
    click.echo("╚══════════════════════════════════════╝")
    click.echo(f"  Target : {connstring}")
    click.echo(f"  Image  : {image}")
    click.echo(f"  Size   : {image.stat().st_size / 1024:.1f} KiB")

    _run_dfu("udp", connstring, image)


# ── confirm ────────────────────────────────────────────────────────────────


@cli.command()
@click.argument("host", required=False)
@click.option(
    "--port",
    "-p",
    default=DEFAULT_PORT,
    show_default=True,
    help="UDP port.",
)
def confirm(host: str | None, port: int) -> None:
    """Confirm the running image over UDP so MCUboot does not roll back.

    Must be called after a successful 'dfu.py ip' upload and reboot while the
    new image is still live.  Marks the active image as permanently confirmed.

    HOST may include a port suffix (e.g. 10.23.23.195:1337).

    \b
    NOTE: mcumgr serial confirm is unreliable on Zephyr 4.x (SMP v2).
          UDP is used here because it is already proven working.

    \b
    Examples:
      dfu.py confirm
      dfu.py confirm 10.23.23.195
      dfu.py confirm zephyr-instrument.local
    """
    _require_mcumgr()

    resolved_host = host or DEFAULT_HOST
    if ":" in resolved_host:
        resolved_host, port_str = resolved_host.rsplit(":", 1)
        port = int(port_str)
    connstring = f"{resolved_host}:{port}"

    click.echo("╔══════════════════════════════════════╗")
    click.echo("║        MCUmgr Image Confirm           ║")
    click.echo("╚══════════════════════════════════════╝")
    click.echo(f"  Target : {connstring}")

    base_cmd = [MCUMGR, "--conntype", "udp", "--connstring", connstring]

    click.echo("\n── 1/2  Confirming active image ─────────────────")
    _run(base_cmd + ["image", "confirm"])
    click.secho("  ok", fg="green")

    click.echo("\n── 2/2  Image list ──────────────────────────────")
    img_list = _run(base_cmd + ["image", "list"], capture=True)
    click.echo(img_list.rstrip())

    click.echo()
    click.secho("✓  Image confirmed. MCUboot will not roll back on next reset.", fg="green")


# ---------------------------------------------------------------------------

if __name__ == "__main__":
    cli()
