# Settings / menu config — how to change mic, offsets, brightness, etc.

Reversed to answer "how do the small features (mic toggle, front offset,
brightness, the settings menu) actually work, and how can the own UI change them?"

## Architecture
cardv owns all camera settings. Storage:
- **`/misc/config.ini`** — an **iniparser** INI file, keys `Camera.Menu.<Name>`
  (the canonical runtime store).
- **nvconf** — U-Boot env, for the subset that must survive before the FS mounts.

cardv functions: `iniparser_*`, `dictionary_*`, `nvconf_*` (`nvconf_set`,
`nvconf_commit`, `load_nvconf`), `MenuSetting_Init` / `DefaultMenuSettingInit`,
`cardv_menu_updateSettingFromConfig`, `cardv_menu_updateSettingToBootEnvAndConfig`
(apply live + persist), `ListAllMenuSetting`.

euiapp side: `app_setting_get(id)` is a ~87-entry jump table (ids 1..0x57) over an
in-memory struct; `app_setting_set(id,val)` writes that struct; `app_setting_save`
is a **stub** — persistence is cardv's job, driven by a menu command.

cardv command handlers (named, `cardv_cmd_handler_*(argc, argv)`): `update_menu_setting`,
**`Bklight`**, `record`, `capture`, `enter_menu`/`exit_menu`, `Adasswitch`,
`RtspSwitch`, `SensorFlip`, `setAWB/setISO/setGamma/setScene/setEffect/…`. The
numeric IPC codes we already use (0x301 record, 0x401 capture, …) route to these;
`update_menu_setting` takes the key + value as strings. (The code→handler dispatch
is registered at runtime, not a static table — tracing cardv's receive loop to get
`update_menu_setting`'s exact numeric code + payload is the one remaining step for
the *live* path.)

## The small features, concretely
| Feature | Setting key | How the own UI can set it |
|---|---|---|
| **Mic on/off** (#5) | `Camera.Menu.SoundRecord` | write config.ini + cardv reload, or the menu IPC command |
| **Front vertical offset** (#4) | `Camera.Menu.Foffset` | same — this is the **safe** route (the live-drag `0xa1c/0xa1d` path destabilised cardv) |
| **Brightness** (#5) | `Camera.Menu.Bklight` / `BklightAuto` / `BklightRatio` | **direct PWM** `/sys/class/pwm/pwmchip0/pwm3/duty_cycle` for instant effect (we already drive the backlight); write the setting too if it should persist |
| Backline on/off | `Camera.Menu.BacklineStatus` | setting |
| Reverse crop offset | `Camera.Menu.BackCaroffset` | setting (cardv crops by this) |

## Own-UI implementation options (any setting)
1. **Direct sysfs** — only brightness (PWM) has a direct knob; instant, no cardv.
2. **Write `/misc/config.ini`** (`Camera.Menu.X=val`, iniparser format) then trigger
   a reload. Simplest; persists. A plain reboot also applies it. For a *live*
   reload without reboot, send the menu command (below).
3. **cardv menu IPC command** — the clean live path euiapp uses:
   `update_menu_setting` with key+value strings over the Cardv_Recv queue (same
   transport as our other codes). Needs the exact code + payload (next step).

### Recommendation
- **Brightness**: wire PWM now (instant), optionally persist `Bklight`.
- **Mic / front offset**: write `/misc/config.ini` + reboot-to-apply as the v1
  (simple, safe), then add the live `update_menu_setting` IPC once its code/payload
  is traced.
- A **settings screen** in the own UI is then just a config.ini editor over the
  `Camera.Menu.*` keys (read with our own tiny INI parser; cardv's
  `ListAllMenuSetting` enumerates them).

Open: exact numeric code + payload of `update_menu_setting` (trace cardv's command
receive loop); the handful of settings that live in nvconf vs config.ini.
