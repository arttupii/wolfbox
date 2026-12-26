# WOLFBOX G850 Pro — custom firmware / modding

Reverse-engineering and modding notes for the **WOLFBOX G850 Pro** 4K mirror
dash cam, plus a development workflow for running your own build of the UI
application without reflashing.

> Personal research on hardware I own. No vendor binaries are redistributed here —
> only findings and my own tooling. Firmware images come from the vendor:
> <https://wolfbox.com/pages/firmware> (G850 Pro: `G850pro_20241114G`).

**New here? Start with [`docs/reverse-engineering.md`](docs/reverse-engineering.md)** —
the single consolidated reference (platform, root, IPC code table, display/touch,
camera/view model, reverse detection, parkline geometry, key addresses, open
questions). This README covers platform + root + dev workflow; the sub-docs go
deep on each area.

### Repository map
| Path | What |
|---|---|
| `docs/reverse-engineering.md` | **master RE reference** (read this first) |
| `docs/*.md` | deep-dive notes per area (firmware, parkline bug, own-UI interfaces, **playback & file management**, **settings/config**, …) |
| `ui/` | from-scratch replacement UI (musl static `euiapp`): fb, touch, backlight, cardv IPC, icon toolbar, view switching, vertical pan, record/photo/lock, GPIO47 auto-reverse |
| `tools/` | dev loop — run a build from `/tmp` (`RunAndWatch.sh`, `UploadAndTry.sh`, `wifi-run.sh`, `restore.sh`) |
| `parkline-fix/` | binary-patch tooling to fix the stock reverse guide lines (version-tolerant; extracts euiapp from the `.bin`), + its investigation |
| `STATUS.md` | short what-works / what-doesn't list |

## Hardware / platform

| | |
|---|---|
| SoC | SigmaStar **SSC8838G** (ARM Cortex-A7, armhf, glibc) |
| Kernel | Linux **4.9.227** (U-Boot `uImage`) |
| Bootloader | U-Boot (lzma `uImage`), **no secure boot** |
| Userland | BusyBox **v1.20.2** |
| WiFi | AIC8800 (`aic8800_fdrv`) |
| App | `euiapp` (UI, EasyUI/zkgui) + `cardv` (recorder) + GoAhead web/CGI |

## Firmware image

`SigmastarUpgradeSD_SSC8838G.bin` is a standard SigmaStar SD upgrade image —
**unsigned and unencrypted**. A readable U-Boot script header at the start
defines the partition layout and the byte offsets of each component inside the
`.bin` (`fatload mmc 0 <addr> <file> <bytes> <pos>`).

Components (carve by `<pos>`/`<bytes>`):

| Partition | Format |
|-----------|--------|
| `uboot` | `uImage` (lzma) |
| `kernel` | `uImage` |
| `rootfs` | **gzip → cpio** initramfs (`rootfstype=ramfs`) |
| `miservice` → `/config` | UBIFS |
| `customer` → `/customer` | UBIFS |
| `oneed_cust` → `/oneed_cust` | UBIFS |
| `misc`, `kaiyi_activate` | fwfs / data |

See [`docs/firmware-analysis.md`](docs/firmware-analysis.md).

## Root access — "unprotected Linux"

- **UART serial console** — `inittab` runs `::respawn:-/bin/sh` → instant root,
  **no password**, no WiFi needed. Cleanest, no-flash route.
- **Telnet** — `busybox telnetd&` starts at boot. The root password is **empty**
  (`/etc/passwd` holds `root:qdGt8T0XjiWXI`, which is `crypt("", "qd")`). Log in
  as `root` with a blank password. WiFi is **off by default** — enable AP from the
  camera menu first, then `telnet 192.168.x.1`.
- **GoAhead CGI** (`Config.cgi`) — unauthenticated, runs as root, builds shell
  commands with `system()`/`popen()` from user-supplied `value` (e.g.
  `date -s "%s-..."` for the TimeStamp setting, and a `./CGI_PROCESS.sh %s %s`
  passthrough). Likely command injection over WiFi with no password. **Untested.**

## Persistence (no reflashing)

- **rootfs is volatile** — it's a gzip-cpio **initramfs** reloaded from flash
  every boot. Edits to `/etc`, `/bin`, `/etc/passwd`, `/etc/inittab` **do not
  persist**.
- **UBI volumes persist** — `/config`, `/customer`, `/oneed_cust` (UBIFS, rw).
- **Persistent boot hooks** (run by `demo.sh` each boot, live in UBI volumes):
  - `/oneed_cust/sensor_insmod.sh`
  - `/customer/wifi/rcInsDriver.sh`  ← best place for your own startup lines
  - `/oneed_cust/UI/ol_ui/euiapp`

See [`docs/persistence-and-dev-workflow.md`](docs/persistence-and-dev-workflow.md).

## Application development workflow

**Never overwrite the original `euiapp`.** Run your build from `/tmp` instead —
`/tmp` is tmpfs, so a reboot restores stock behaviour automatically.

`euiapp` loads its resources with **relative** paths (`./FactRes/ui/*.xml`), so it
must run with `cwd = /oneed_cust/UI/ol_ui`, even when the binary lives in `/tmp`.

[`tools/UploadAndTry.sh`](tools/UploadAndTry.sh) (runs on your Mac):
1. kills every running `euiapp` (original **and** a previous `/tmp` build),
2. the device pulls the new binary via `wget` (Mac serves it over HTTP),
3. copies it to `/tmp/euiapp`, launches it detached with the right cwd,
4. original binary untouched.

```sh
./tools/UploadAndTry.sh ./build/euiapp     # DEV=192.168.1.1 overrides the device IP
```

Restore stock UI without rebooting: [`tools/restore.sh`](tools/restore.sh).

## File transfer

The device has BusyBox `wget`, `ftpd`, `tftpd`, `httpd`, `tcpsvd` — but **no
`scp`/`sftp-server`**, so native SSH file transfer does not work out of the box.
Use the device's own tools, e.g. a writable FTP server on the device:

```sh
busybox tcpsvd -vE 0.0.0.0 21 ftpd -w / &     # on the device
curl -T euiapp ftp://192.168.x.1/oneed_cust/UI/ol_ui/   # from the Mac
```

## SSH (optional)

`/customer/ssh/sbin/sshd` (OpenSSH, host keys included) ships on the device but is
**not started**. Enable it persistently from `rcInsDriver.sh`; set
`PermitRootLogin yes`, `UsePrivilegeSeparation no`, an `AuthorizedKeysFile` under
`/customer/ssh/`, and `chmod 600` the host keys. Details in the persistence doc.

## OTA mechanism

`run_ota.sh` sets a U-Boot env flag and reboots:

```sh
fw_setenv ota_upgrade_status 1
reboot
```

U-Boot then performs the actual flashing from the SD image.

## Status

Confirmed and working: platform, image layout + automated UBIFS extraction,
filesystem volatility, telnet/UART root, bundled sshd, OTA path, dev workflow;
display (`/dev/fb0`), backlight PWM, touch (Goodix), **cardv SysV-msgqueue IPC and
its code table**, camera-view switching, vertical pan (`0xa1e`), record/photo/lock,
reverse detection (GPIO47). A from-scratch replacement UI runs from `/tmp`.

Open: the reverse guide-line fix (parkline tracks the vertical view) — root-caused
(`screenOriginY_Rcw` is computed but never applied to the backline; the stock
draw/hit-test coupling makes in-place patching fragile), binary-patch tooling
built, recommended home is drawing the lines in the own UI (M4). The `Config.cgi`
command-injection vectors remain static-analysis only. Full detail and next steps:
[`docs/reverse-engineering.md`](docs/reverse-engineering.md) and
[`STATUS.md`](STATUS.md).

---

*Shared in case it helps someone continue. Everything here is findings + original
tooling on hardware I own; no vendor binaries are redistributed.*
