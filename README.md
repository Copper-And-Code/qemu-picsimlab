# QEMU with an ESP32-S3 for PICSimLab hosts: a Copper and Code fork

This repository is a fork of [lcgamboa/qemu](https://github.com/lcgamboa/qemu), the QEMU of
[PICSimLab](https://github.com/lcgamboa/picsimlab), taken from its branch `picsimlab-esp32` at
commit `fac9a4689b` (2026-11-22). The fork's work is on the branch `velxio-s3`, the default one.

**What it adds.** The `esp32s3-picsimlab` machine: an ESP32-S3 for a host that loads QEMU as a
library, next to the `esp32-picsimlab` and `esp32c3-picsimlab` machines the upstream has. With it,
on the same host interface: I2C0 and I2C1, the UART's baud rate, the picture of the RGB panel for
a host without a display, WiFi, LEDC (8 channels) and IO_MUX, RMT transmit, the GP-SPI2 master and
Winbond flash models for 4 and 8 MB images. Beside the machine: two calls for the host,
`qemu_picsimlab_enable_spi_cs_events` (ESP32 and ESP32-S3) and `qemu_picsimlab_set_apin_waveform`
(ESP32, ESP32-S3 and ESP32-C3); the WiFi access point `Velxio-GUEST`; and
`ESP32_WIFI_INTERNET_ONLY` in the environment, for a public host.

**What it is for.** The [Copper and Code fork of Velxio](https://github.com/Copper-And-Code/velxio),
which runs its ESP32 boards on these libraries; its ESP32-4848S040 runs on `esp32s3-picsimlab`.

**Releases.** [One per tag `velxio-*`](https://github.com/Copper-And-Code/qemu-picsimlab/releases):
an archive for Linux x86_64 with `libqemu-xtensa.so`, `libqemu-riscv32.so` and the ESP32 ROM
images, built by [`.github/workflows/velxio-release.yml`](.github/workflows/velxio-release.yml).
The source of a release is this repository at its tag.

**Licence.** GPL-2.0, as QEMU: [COPYING](COPYING). The ROM images are Espressif's and not part of
that. Their copyright notice, and what Espressif states of their licence (it gives one for the
same ROMs as ELF files), are in
[`.github/workflows/scripts/velxio-roms/`](.github/workflows/scripts/velxio-roms/ESP32-ROMS.txt),
which the release script puts into the archive (the archives up to `velxio-2026.11.27c` do not
have them). The fork's decisions are in [docs/decisions.md](docs/decisions.md).

> A personal, experimental project. It is not affiliated with, sponsored or endorsed by the QEMU
> project, Espressif or PICSimLab; their names only identify the software and the chips it builds
> on.

---

> **Everything below is the README of lcgamboa/qemu, unchanged** (branch `picsimlab-esp32`, commit
> `fac9a4689b`).

# QEMU for use with PICSimLab

This fork contains a modified version of the [Espressif QEMU](https://github.com/espressif/qemu) used by the [PICSimLab](https://github.com/lcgamboa/picsimlab) simulator. This version has been altered to compile QEMU as a dynamic library using the [build_libqemu-esp32.sh](https://github.com/lcgamboa/qemu/blob/picsimlab-esp32/build_libqemu-esp32.sh) script.

Additionally, this fork adds support for WIFI from the [a159x36 QEMU fork](https://github.com/a159x36/qemu) and ESPNOW to the [Espressif QEMU](https://github.com/espressif/qemu).

Official [QEMU README](https://github.com/lcgamboa/qemu/blob/picsimlab-esp32/README.rst)

# Differences from the Espressif QEMU fork

* Support for compiling as a dynamic library
* WIFI support (Station and SoftAP modes) for ESP32 and ESP32C3
* ESP-NOW protocol support for ESP32 and ESP32C3
* ESP32 an ESP32C3 IOMUX

# Using WIFI support

To enable WIFI support, pass the following option in the command line:

For ESP32: "-nic user,model=esp32_wifi":

```
qemu-system-xtensa -M esp32-picsimlab -drive file=flash_file.bin,if=mtd,format=raw \
  -drive file=esp32_file.efuse,if=none,format=raw,id=efuse \
  -global driver=nvram.esp32.efuse,property=drive,value=efuse \
  -serial stdio -gdb tcp::1234 -global driver=timer.esp32.timg,property=wdt_disable,value=true \
  -nic user,model=esp32_wifi,net=192.168.4.0/24,hostfwd=tcp::16555-192.168.4.15:80 
```

For ESP32C3 -nic user,model=esp32c3_wifi:
```
./qemu-system-riscv32 -M esp32c3-picsimlab -drive file=flash_file.bin,if=mtd,format=raw \
  -drive file=esp32c3.efuse,if=none,format=raw,id=efuse \
  -global driver=nvram.esp32c3.efuse,property=drive,value=efuse \
  -serial stdio -gdb tcp::1234 -icount shift=3,align=off,sleep=on \
  -global driver=timer.esp32c3.timg,property=wdt_disable,value=true \
  -nic user,model=esp32c3_wifi,net=192.168.4.0/24,hostfwd=tcp::16555-192.168.4.15:80
```

In Station mode, you must use one of the [hardcoded SSIDs](https://github.com/lcgamboa/qemu/blob/7a976c88ebf7338f25b7079d8595d262fb48cc43/hw/misc/esp32_wifi_ap.c#L65) (PICSimLabWifi, Espressif, or MasseyWifi) without a password. 

The MAC address is defined for for ESP32C3 in bytes from offset 0x18 to 0x1D in the efuse file. For ESP32 in bytes from offset 0x4 to 0x9 and the [MAC CRC](https://gist.github.com/igrr/3537f8ddb03a50aa980e2e0c121c7581) inf offset 0xA in the efuse file.   


For use with ESP-NOW, configure the WIFI interface as socket mcast and ensure each device has a different MAC address in the .efuse file.
```
-nic socket,model=esp32_wifi,id=u1,mcast=230.0.0.1:1234
```
