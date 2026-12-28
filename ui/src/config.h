/* config.h — read/write camera menu settings via the device's nvconf tool.
 *
 * The camera menu settings (mic, offsets, brightness, …) are nvconf variables
 * keyed `Camera.Menu.<Name>`, type 0 — exactly how cardv accesses them
 * (`nvconf set 0 Camera.Menu.VoiceSwitch %s`). We shell out to the same tool.
 * Note: cardv reads most of these when it (re)starts a recording or at boot, so a
 * change may apply at the next clip / reboot rather than instantly.
 */
#ifndef CONFIG_H
#define CONFIG_H

/* Camera.Menu.<key>; returns the stored int, or `defval` if unavailable. */
int config_get_int(const char *key, int defval);

/* set Camera.Menu.<key> = val; returns 0 on success. */
int config_set_int(const char *key, int val);

/* Camera.Menu.<key> read as a boolean: "ON"->1, "OFF"->0, numeric !=0 ->1,
 * else `defval`. Use for enum ON/OFF keys like BacklineStatus. */
int config_get_onoff(const char *key, int defval);

#endif
