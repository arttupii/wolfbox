# Firmware analysis — SSC8838G SD upgrade image

## Image format

`SigmastarUpgradeSD_SSC8838G.bin` is a plain SigmaStar SD upgrade image. It begins
with a human-readable U-Boot script that defines the flash layout and loads each
component with `fatload mmc 0 0x21000000 $(SdUpgradeImage) <bytes> <pos>` followed
by `nand write` / `ubi write`. `<pos>` is the byte offset inside the `.bin`,
`<bytes>` the length. No signature, no encryption.

## Partition map

| Partition | File offset (`pos`) | Length (`bytes`) | Format | Mount |
|-----------|---------|---------|--------|-------|
| `ipl` | `0x0000B000` | `0x00008F00` | IPL | — |
| `ipl_cust` | `0x00014000` | `0x00006920` | IPL cust | — |
| `uboot` | `0x0001B000` | `0x0004AC14` | `uImage` (lzma U-Boot) | — |
| `kernel` | `0x00066000` | `0x00226A4F` | `uImage` (Linux 4.9.227) | — |
| `rootfs` | `0x0028D000` | `0x00B3EAED` | gzip → cpio initramfs | `/` (ramfs) |
| `miservice` | `0x00DCC000` | `0x00193000` | UBIFS | `/config` |
| `customer` | `0x00F5F000` | `0x0118F000` | UBIFS | `/customer` |
| `misc` | `0x020EE000` | `0x000A0000` | data | — |
| `oneed_cust` | `0x0218E000` | `0x00991000` | UBIFS | `/oneed_cust` |
| `kaiyi_activate` | `0x02B1F000` | `0x00040000` | data | — |

> Note: in the script the `customer` entry has `bytes`/`pos` in the order
> `0x118f000 0xf5f000` — easy to swap. `pos` is the **second** number.

## Carving & unpacking

```sh
# carve a component:  dd skip=<pos> count=<bytes> bs=1  (or slice in Python)

# rootfs: gzip-compressed cpio (initramfs)
dd if=fw.bin bs=1 skip=$((0x28D000)) count=$((0xB3EAED)) of=rootfs.gz
gunzip rootfs.gz
cpio -idm < rootfs            # extract

# UBIFS volumes
ubireader_extract_files -k -o miservice_fs  miservice.bin
ubireader_extract_files -k -o customer_fs   customer.bin
ubireader_extract_files -k -o oneed_cust_fs oneed_cust.bin
```

`uboot` and `kernel` are legacy `uImage` (magic `27 05 19 56`); `rootfs` is gzip
(`1f 8b 08`); the UBIFS volumes start with the UBIFS node magic (`31 18 10 06`).

## Boot flow

`/etc/profile` mounts the UBIFS volumes and sources `/bootconfig/demo.sh`, which:

1. `insmod` SigmaStar MI SDK modules (`mi_sys.ko` with `config.ini`, venc/isp/…)
2. `source /oneed_cust/sensor_insmod.sh`  *(persistent)*
3. `source /oneed_cust/create_soft_link.sh`  *(persistent)*
4. mount configfs, seed `/config` defaults (cgi_config.bin, net_config.bin)
5. `cardv /oneed_cust/default.ini &`  — the recorder
6. `insmod` USB-gadget + WiFi (`cfg80211.ko`) modules
7. `/customer/wifi/rcInsDriver.sh`  *(persistent — WiFi bring-up; off by default)*
8. `cd /oneed_cust/UI/ol_ui && ./euiapp &`  — the UI

## Application stack

- **`euiapp`** — `/oneed_cust/UI/ol_ui/euiapp`. ARM ELF, **not stripped, with
  debug_info** (~5900 symbols, C++). UI layer on EasyUI/zkgui; screens defined as
  **relative-path** XML in `./FactRes/ui/*.xml`. Talks to `cardv` over IPC
  (`IPC_MsgToCardv_*`, `/tmp/cardv_fifo`, `CardvImpl`).
- **`cardv`** — recorder process. Controlled by `cardv_msg <code>` and
  `/tmp/cardv_fifo` (e.g. `echo rtsp 1 > /tmp/cardv_fifo` enables an RTSP stream).
- **GoAhead** — `/customer/wifi/webserver/`, `www/cgi-bin/Config.cgi` (ARM ELF,
  not stripped). Unauthenticated phone-app CGI API; see README for the injection
  surface.
- **OpenSSH** — `/customer/ssh/` (sshd + host keys), present but not started.

## Config.cgi — injection surface (static, unconfirmed)

`Config.cgi` uses `system()`/`popen()` with `sprintf`-built commands embedding the
user `value`:

- `date -s "%s-%s-%s %s:%s:%s"` — TimeStamp setter (`?property=Camera.Preview.MJPEG.TimeStamp&value=...`)
- `./CGI_PROCESS.sh set %s %s 1>&2` — property/value passthrough
- `echo … %s > /tmp/cardv_fifo`, `cat /dev/null > %s`

Whether `value` is escaped before `system()` needs confirming on-device (or in a
disassembler). The web API has no auth (`conf/auth.txt` is the empty GoAhead
template) and runs as root.
