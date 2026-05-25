# Configuration fragments

Included into the build via `EXTRA_CONF_FILE` in `CMakeLists.txt`.

| File | Purpose |
|---|---|
| `cpp.conf` | C++ runtime support |
| `debug.conf` | Debug / RTT logging |
| `http.conf` | HTTP server (serves SCPI manual and web UI from `/disk`) |
| `logging.conf` | Logging backends and levels |
| `mcumgr.conf` | MCUmgr transports + management groups (includes FS upload) |
| `mcumgr_mcuboot.conf` | MCUmgr OTA image group (sysbuild only) |
| `networking.conf` | TCP/IP stack, DHCP, mDNS, telnet |
| `shell.conf` | Zephyr shell + flash/filesystem shell commands + settings file backend |
| `spi.conf` | SPI bus |
| `storage.conf` | LittleFS disk driver config (explicit dependency documentation) |
| `uart.conf` | Extra UART config |
| `usb.conf` | USB device stack (CDC-ACM) |

## Flash / disk layout

Each board overlay mounts its storage flash as a single LittleFS volume at `/disk`:

| Board | Flash | Disk size |
|---|---|---|
| `frdm_mcxn947` | 8 MB W25Q64 QSPI (`storage_partition`) | 8 MB |
| `rp2350_eth` | 4 MB internal (`storage_partition`) | ~2.3 MB |
| `native_sim` | 2 MB simulated (`disk_partition` @ 0x100000) | 1 MB |

Everything persistent lives on `/disk`:

```
/disk/settings      ← settings file backend (CONFIG_SETTINGS_FILE_PATH)
/disk/index.html    ← web UI (uploaded via mcumgr or HTTP PUT)
/disk/app.js        ← web UI JavaScript
```

Upload web files via mcumgr:

```sh
mcumgr --conntype udp --connstring <device>.local:1337 \
       fs upload index.html /disk/index.html
```
