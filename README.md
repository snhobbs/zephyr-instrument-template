# Zephyr Based Test & Measurement Instrument Demo

Skeleton structure for a SCPI controlled instrument.

Device specific features are kept to a minimum and sections can be enabled / disabled with Kconfig.

## Supported / Tested SOCs

- RP2350
- MCXN947

## Features

- conf file centered project reduces the amount of unnecessarily cloned code
- T2 project structure

This focuses on exposing sensible settings and controls commonly used by instruments.

- Non-volatile Settings & and interface to set them
- SCPI control
- Shell access
- Logging
- Blinky
- DFU / Bootloader

In a minimal device the shell and logging may be turned off with errors and control exclusively done with SCPI.

In a larger device like the MCXN947 the configuration exposes all combination of controls.

- Settings:
  - SCPI, Shell, or MCUMgr. Depending on the type of setting. A factory calibration or key provisioning suggests using MCUMgr if available. For connectivity options it makes sense to use the TCP and serial Shell with some commands not exposed to the TCP shell, requiring physical access to the device.
- SCPI control over USB-UART, UART, TCP, or console. Console can be used but conflicts with logging.
- Shell over serial or TCP. Use command filtering to expose a command superset to the more trusted connection.
- Logging over serial or TCP

- Set IP address or operating mode
- Calibration data
- User settings

## Organization

### Workspace

This project includes a setup script that creates a [T2 workspace](https://docs.zephyrproject.org/latest/develop/west/workspaces.html).
This makes it easy to get started and keeps workspace settings under version control without breaking `west`'s topology requirements.

```sh
git clone <application> <application location>
sh <application location>/setup.sh
west update
```

Change board targets either by calling `west config build.board {BOARD}` or editing and rerunning the setup script.

### Conf files

Extra conf files are kept in `<application location>/confs` and included in `<application location>/CMakeLists.txt`.
This is equivalent to adding the command line argument `west build app -- EXTRA_CONF_FILE="..."` as used in most zephyr examples.

```cmake
set(EXTRA_CONF_FILE
    ${CMAKE_CURRENT_LIST_DIR}/confs/cpp.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/logging.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/shell.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/usb.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/networking.conf
    CACHE STRING "Zephyr configuration files")

if(DEFINED SYSBUILD)
 list(APPEND EXTRA_CONF_FILE
       ${CMAKE_CURRENT_LIST_DIR}/confs/mcumgr_mcuboot.conf)
endif()
```

### Source files

Each feature is kept in its own source file and header. Source files are included in CMakeLists.txt using Kconfig settings:

```cmake
zephyr_library_sources_ifdef(CONFIG_APP_SCPI src/scpi.cpp)
```

## Features

### MCUBoot & MCUMGR / SMP

_Note on `serial`_ Serial is a specific subsystem that has drivers for different transport layers. Read through `zephyr/drivers/serial` for the different connectivity options. For this demo I'm using USB ACM for all of the serial connections.

MCUBoot is used as a second stage bootloader with two slots. An MCUmgr serial interface is exposed for serial loading and recovery.

To get started first flash the MCUBoot bootloader using the method supported by your board. Once the bootloader is installed, upload the image over MCUmgr.

On the RP2350, put the board into the ROM bootloader and then run:

```sh
cp build/rp2350_eth/rp2350a/m33/mcuboot/app/mcuboot/zephyr/zephyr.uf2 /media/usr/RP2350
smpmgr --loglevel INFO --port /dev/ttyACM0 upgrade build/rp2350_eth/rp2350a/m33/mcuboot/app/app/zephyr/zephyr.signed.bin
```

No boot entry button or USB DFU are enabled in this example but these can be used to force entry into the second stage bootloader.

Read more about [Simple Management Protocol (SMP)](https://docs.zephyrproject.org/latest/services/device_mgmt/smp_protocol.html), [MCUboot serial recovery](https://raw.githubusercontent.com/zephyrproject-rtos/mcuboot/refs/heads/main/docs/serial_recovery.md), and [MCUmgr](https://docs.zephyrproject.org/latest/services/device_mgmt/index.html#device-mgmt).

Once in the application MCUmgr is tunneled through the shell so the images can be uploaded, files loaded, and shell commands can be called (you can tunnel through the shell to MCUmgr and then from MCUmgr to the shell).

There are other transport layers supported for MCUmgr. The shell transport layer is used so this is available over TCP, bluetooth, USB, and serial as needed.

[`smpmgr`](https://github.com/intercreate/smpmgr) is a solid python tool to interact with the MCUmgr server:

```sh
smpmgr --loglevel INFO --port /dev/ttyACM1 upgrade build/rp2350_eth/rp2350a/m33/mcuboot/app/app/zephyr/zephyr.signed.bin
smpmgr --port /dev/ttyACM1 shell "mcuboot request_upgrade"
smpmgr --port /dev/ttyACM1 shell "kernel reboot"
```

_Note: Console is on ACM device 0 and shell is on ACM device 1 in the application_

### bindesc

Zephyr feature which compiles in the kernel version, build data, and app version data into a standard location that can be read with `west bindesc dump`.

```sh
> west bindesc dump zephyr.bin
APP_BUILD_VERSION "d80a3e4a9b98"
APP_VERSION_MAJOR 1
APP_VERSION_MINOR 0
APP_VERSION_NUMBER 65536
APP_VERSION_PATCHLEVEL 0
APP_VERSION_STRING "1.0.0"
BUILD_DATE_TIME_STRING "2026-02-04T05:30:00+0000"
C_COMPILER_NAME "GNU"
C_COMPILER_VERSION "12.2.0"
CXX_COMPILER_NAME "GNU"
CXX_COMPILER_VERSION "12.2.0"
HOST_NAME "d2992e365583"
KERNEL_VERSION_STRING "4.3.0"
```

### SCPI

SCPI is exposed over multiple transport layers including console, uart, and TCP sockets.

#### Console SCPI

The console is used for SCPI using get_char and printk. This should be used for testing only as it removes the ability to log without causing communication errors.

#### TCP SCPI

A TCP socket is used for raw SCPI (plain text). The service is advertised with mDNS to make it discoverable by VISA. mDNS scanning for raw ports is not currently supported by pyVISA but is supported by the NI backend.

[VXI-11](https://vxibus.org/files/VXI_Specs/VXI-1_Rev_3.pdf) or [HiSLIP](https://www.ivifoundation.org/downloads/Protocol%20Specifications/IVI-6.1_HiSLIP-2.0-2020-04-23.pdf) are more common device protocols with libraries available. VXI-11 has a mature OSS library available: [libvxi](https://github.com/lxi-tools/liblxi).

#### UART / USB-Serial SCPI

Plain text SCPI over a serial interface. This will be discovered by pyVISA and VISA but can be confused with other serial devices.

#### USBTMC SCPI

Not implemented. This requires switching USB stacks since USBTMC is not a supported device in zephyr's USB stack. [TinyUSB](https://github.com/hathach/tinyusb) supports USBTMC and can be ported with some effort.

### Shell

On the RP2350 example the shell is available both on USB CDC and telnet by way of USB Ethernet.
MCUmgr is set up to be tunneled through the shell making firmware updates simple.
One use of the shell is to help with command discovery for the SCPI interface. The shell should include a 'help' function that can hold the SCPI programming manual for command discovery.

### Settings Subsystem

Littlefs is used as a file system on the device flash. This is useful for configuring the device and storing non-volatile settings.
These can be set directly from the shell or exposed selectively through SCPI.

## TODO

- Add an auto generated programming manual for the SCPI available with a shell command.
- Add an improved settings parser
- Add an HTTP server with SCPI programming help and device information.
- SCPI transport layers are not finished

## RP2350

_Note on USB Devices: In the RP2350 example I use the USB for all serial devices and as an ethernet device. When doing this make sure enough `CONFIG_USB_MAX_NUM_TRANSFERS` is large enough. Full-duplex devices require 2x the number of devices otherwise the transfers will quietly fail_

## Similar Projects

- <https://github.com/ehunck/lxi-zephyr-demo>
