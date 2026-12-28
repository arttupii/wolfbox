#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <strings.h>

#define NVCONF "/customer/wifi/nvconf"

static int nvconf_path_ok(void) {
    FILE *f = fopen(NVCONF, "rb");
    if (f) { fclose(f); return 1; }
    return 0;
}

int config_get_int(const char *key, int defval) {
    if (!nvconf_path_ok()) return defval;
    char cmd[160];
    snprintf(cmd, sizeof cmd, "%s get 0 Camera.Menu.%s 2>/dev/null", NVCONF, key);
    FILE *p = popen(cmd, "r");
    if (!p) return defval;
    char buf[160] = {0};
    size_t n = fread(buf, 1, sizeof buf - 1, p);
    pclose(p);
    if (!n) return defval;
    /* output looks like "Camera.Menu.X=1;;" — take the int after the last '=' */
    char *eq = strrchr(buf, '=');
    const char *s = eq ? eq + 1 : buf;
    while (*s && !(isdigit((unsigned char)*s) || *s == '-')) s++;
    if (!*s) return defval;
    return (int)strtol(s, NULL, 10);
}

int config_get_onoff(const char *key, int defval) {
    if (!nvconf_path_ok()) return defval;
    char cmd[160];
    snprintf(cmd, sizeof cmd, "%s get 0 Camera.Menu.%s 2>/dev/null", NVCONF, key);
    FILE *p = popen(cmd, "r");
    if (!p) return defval;
    char buf[160] = {0};
    size_t n = fread(buf, 1, sizeof buf - 1, p);
    pclose(p);
    if (!n) return defval;
    /* output looks like "Camera.Menu.X=ON;;" — take the value after the last '=' */
    char *eq = strrchr(buf, '=');
    const char *s = eq ? eq + 1 : buf;
    while (*s == ' ' || *s == '\t') s++;
    if (!strncasecmp(s, "ON", 2))  return 1;
    if (!strncasecmp(s, "OFF", 3)) return 0;
    if (isdigit((unsigned char)*s) || *s == '-') return strtol(s, NULL, 10) != 0;
    return defval;
}

int config_set_int(const char *key, int val) {
    if (!nvconf_path_ok()) return -1;
    char cmd[160];
    snprintf(cmd, sizeof cmd, "%s set 0 Camera.Menu.%s %d >/dev/null 2>&1",
             NVCONF, key, val);
    return system(cmd);
}
