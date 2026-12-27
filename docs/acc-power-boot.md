# ACC / power / boot / the reverse-view delay

Why the camera takes several seconds to show the reverse view when the car is
started, and what is (and isn't) fixable.

## Power model (confirmed)

The hardwire kit feeds the device **constant battery (B+) plus an ACC sense line**.
Power is managed in software, not by cutting the rail:

- `/sys/devices/soc0/soc/soc:Vbus-Acc_Det/acc_det` — ACC present?
- `…/acc_enable` — **software power-hold latch**. cardv asserts it to keep the
  regulator on; releasing it powers the SoC down.
- `…/bat_det`, `…/vbus_det` — battery / Vbus present.
- `…/adc-keys/poweron_source`, `…/poweroff_mode`, `…/poweroff_ctrl` — power-state
  driver (`vbus_acc_det.ko`, `adc-keys.ko`).

Because B+ is always present, **power-off is a firmware decision**, not forced by
ACC loss. The device has **no suspend/standby** (no `/sys/power/state`, no
autosleep) — only *fully on* or *fully off*.

Key observation (from the owner): **the device stays alive while ACC is low** — the
reverse view works with the car off (parking mode, powered from B+). The problem is
the **transition when ACC comes on (engine start): the device reboots**, and that
cold restart is the delay before the reverse view returns.

## It's a software reboot, not a brownout (confirmed)

`cardv` contains the mechanism outright (strings):

- `g_system_restart_flag`
- `sleep 1 && reboot &`  ← run via `system()`
- `ACC IN`
- `###############ACC connection, Don't power off!`
- `mid_osd_restart_resolution`, `cardv_process_record_seamless_restart`

So on ACC-in cardv does **not** power off ("Don't power off!") — it **reboots**,
almost certainly to switch mode/resolution (parking/reverse → normal driving
record). On this SigmaStar platform a sensor-resolution / encode reconfigure needs
a full pipeline teardown, and the vendor took the easy route: `reboot`. That cold
boot (kernel + ~27 MI module insmods + sensor/ISP bring-up + cardv + `sleep 2` +
euiapp — see the boot flow below) is the delay.

This is firmware-driven, therefore **patchable in principle** — but see the caveat.

## Boot flow (where the time goes)

`kernel → rcS → /etc/profile → /bootconfig/demo.sh`:

1. `demo.sh` exports pwm3 (inversed), insmods input drivers, then **~27 MI kernel
   modules** (mi_sys, isp, vif, venc, disp, scl, vdec, …) — lines 14–35.
2. `source /oneed_cust/sensor_insmod.sh`, clocks (venc 432 MHz, isp 480 MHz), riu
   writes.
3. **`cardv /oneed_cust/default.ini &`** (line 71) — only now does sensor→ISP→VIF→
   DISP come up and a rear preview become possible.
4. SD/USB/WiFi insmods (72–92, in parallel, don't block cardv).
5. **`sleep 2`** (line 95) then **`./euiapp &`** (line 96) — view *composition* is
   euiapp's job, so the reverse view needs euiapp up too.

Note `demo.sh` lives in the **volatile initramfs rootfs** (`/bootconfig`), so edits
there don't persist across reboots unless moved to a persistent partition
(`/oneed_cust`, `/customer`). Boot-time markers: `echo NN >
/sys/class/mstar/msys/booting_time`, readable to measure stages.

## Confirm on device
```sh
cat /proc/uptime                                              # before ACC-on
cat /sys/devices/soc0/soc/soc:adc-keys/poweron_source         # what powered it on
# start the car (ACC on), then again:
cat /proc/uptime                                              # resets to ~0 => it rebooted
cat /sys/class/mstar/msys/booting_time                        # stage timings
```
A reset `uptime` after ACC-on confirms the reboot. `poweron_source` says what
triggered power-on.

## Can the reverse delay be fixed?

| Approach | Verdict |
|---|---|
| Keep the device always ON (hold `acc_enable`) | Instant reverse, but continuous B+ draw (~watts) flattens the car battery in a day or two parked. Why the vendor powers down. |
| Fast-resume standby | Not possible — no suspend/resume support in this kernel/firmware, and MI-pipeline + sensor resume would be a large driver project. |
| **Suppress the ACC-in reboot** (NOP `g_system_restart_flag` / the `system("…reboot…")`) | Firmware-driven, so possible in principle. **Caveat:** the reboot likely performs a needed resolution/mode reconfigure; skipping it may leave the wrong record resolution or break recording. Not free, needs testing. |
| **Boot-time optimization** | Shave the cold boot: drop `sleep 2`, trim/reorder `demo.sh`, bring a minimal rear-camera path (sensor+VIF+DISP) up first and show reverse before the full stack. Reduces, doesn't eliminate. Blocked by the volatile-rootfs persistence issue. |

## Confirmed: the reset fires purely on the ACC rising edge
Owner observation: merely bringing ACC high triggers the reset, every time. The
`sleep 1 && reboot &` (a 1-second-delayed *software* reboot) fits a deliberate
firmware action, not a hardware brownout (a hardware reset wouldn't need a timed
`reboot` command). Still to prove firmware vs hardware definitively: block the
reboot and see if the reset goes away.

## Open for a continuer — tracing/blocking without strace
There is **no strace/gdb/ltrace/perf on the device** (`/bin` = busybox + fwfs only;
BusyBox 1.20.2 has no strace applet), and `reboot` can't be shimmed via PATH
(no `reboot`/`sh` symlinks → busybox runs applets as a **standalone shell**, PATH
ignored). The exact call site is also behind the parkline wall (`cardv` stripped +
`-fPIC`, string/data refs via a base register → no static xref).

Route that works: a small **ptrace** tool (`tools/acc_watch`, built with Zig like
everything else). It SEIZEs `cardv`, follows fork/exec down to the `sh`→`reboot`
grandchild, and watches the ARM **`reboot` syscall (`__NR_reboot` = 88)** plus
`execve`. It logs who fires it (confirming the trigger regardless of how `reboot`
resolves), and with `--block` cancels **only the RESTART** (`reboot(RB_AUTOBOOT)`,
the ACC-on reset) while leaving the ACC-off shutdown (`reboot(RB_POWER_OFF)`) alone —
power-down on ACC-off is wanted and keeps working. If blocking removes the ACC-on
reset, it's firmware (patchable); if the device still resets, it's hardware (power
circuit pulls reset on the ACC rising edge). Note the owner is fine with a reset
when ACC goes *down*; only the ACC-*up* restart is the problem.

Usage: `acc_watch` (log only) / `acc_watch --block` (block the restart) / optional
pid arg. Build with Zig, deploy to `/tmp` and run as root (needs ptrace). Source:
`../tools/acc_watch.c`.
