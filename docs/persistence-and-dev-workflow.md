# Persistence & development workflow

## What persists and what does not

| Path | Backing | Survives reboot? |
|------|---------|------------------|
| `/` (`/etc`, `/bin`, `/etc/passwd`, `/etc/inittab`, `/bootconfig/*`) | initramfs (ramfs) | **No** — reloaded from flash each boot |
| `/tmp` | tmpfs | No |
| `/config` | UBIFS (`miservice`) | Yes |
| `/customer` | UBIFS | Yes |
| `/oneed_cust` | UBIFS | Yes |

Consequence: to change boot behaviour you edit files in the **UBI volumes**, not
the rootfs. The rootfs being volatile is also a safety net — you cannot brick the
device by editing `/etc`; worst case, reboot (or UART) restores it.

## Persistent boot hooks

`demo.sh` (in the volatile rootfs) calls these files, which live in persistent
volumes, so lines added here survive reboot:

- `/oneed_cust/sensor_insmod.sh` — sourced early
- `/customer/wifi/rcInsDriver.sh` — run after module/network setup *(best hook)*
- `/oneed_cust/UI/ol_ui/euiapp` — the UI app itself

## Enable the bundled SSH (optional)

The device ships `/customer/ssh/sbin/sshd` (OpenSSH) + host keys, but nothing
starts it, and there is **no `scp`/`sftp-server`**. To bring it up persistently,
append to `/customer/wifi/rcInsDriver.sh`:

```sh
chmod 600 /customer/ssh/etc/ssh_host_*
/customer/ssh/sbin/sshd -f /customer/ssh/etc/sshd_config
```

and in `/customer/ssh/etc/sshd_config` (persistent):

```
PermitRootLogin yes
PubkeyAuthentication yes
AuthorizedKeysFile /customer/ssh/authorized_keys
UsePrivilegeSeparation no
```

`AuthorizedKeysFile` must point into a persistent volume (`/home/root` is
volatile). `UsePrivilegeSeparation no` avoids needing an `sshd` user / `/var/empty`.
Test in the foreground first: `sshd -D -d -f …`.

Caveat: the host keys are baked into the public firmware image — identical on every
unit. Regenerate them for anything beyond local use.

## File transfer (no scp/sftp)

Use the device's own BusyBox tools:

```sh
# FTP server on the device (it is the AP; the Mac connects to it)
busybox tcpsvd -vE 0.0.0.0 21 ftpd -w / &

# from the Mac (curl is built in; macOS Finder FTP is read-only)
curl ftp://192.168.x.1/oneed_cust/UI/ol_ui/euiapp -o euiapp   # pull
curl -T euiapp ftp://192.168.x.1/oneed_cust/UI/ol_ui/          # push
```

Alternative: `python3 -m http.server` on the Mac + `wget` on the device.

## euiapp dev loop

`euiapp` reads `./FactRes/...` relatively, so it must run with
`cwd = /oneed_cust/UI/ol_ui`. Run your build from `/tmp`, never overwriting the
original:

```sh
killall euiapp
cd /oneed_cust/UI/ol_ui && setsid /tmp/euiapp >/dev/null 2>&1 &
```

`tools/UploadAndTry.sh` automates the whole push-kill-run cycle from the Mac.
`tools/restore.sh` kills any running build and relaunches the stock binary.

If you also modify resources, push a `FactRes` copy and run with that directory as
cwd instead (keep the original `FactRes` intact too).
