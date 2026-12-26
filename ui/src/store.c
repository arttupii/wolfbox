#include "store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define STORE_DIR  "/customer/wolfbox"
#define STORE_FILE STORE_DIR "/ui.ini"
#define STORE_TMP  STORE_DIR "/ui.ini.tmp"

#define MAXK 32
#define KLEN 32

static struct { char k[KLEN]; int v; } tab[MAXK];
static int n = 0;
static int loaded = 0;

static int find(const char *key) {
    for (int i = 0; i < n; i++) if (!strcmp(tab[i].k, key)) return i;
    return -1;
}

void store_load(void) {
    loaded = 1; n = 0;
    FILE *f = fopen(STORE_FILE, "r");
    if (!f) { fprintf(stderr, "store: %s not present yet\n", STORE_FILE); return; }
    char line[96];
    while (fgets(line, sizeof line, f) && n < MAXK) {
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#') continue;
        *eq = 0;
        char *key = line; while (*key == ' ') key++;
        /* trim trailing space on key */
        char *e = key + strlen(key); while (e > key && (e[-1]==' '||e[-1]=='\t')) *--e = 0;
        if (!*key || strlen(key) >= KLEN) continue;
        snprintf(tab[n].k, KLEN, "%s", key);
        tab[n].v = atoi(eq + 1);
        n++;
    }
    fclose(f);
    fprintf(stderr, "store: loaded %d keys from %s\n", n, STORE_FILE);
}

int store_get_int(const char *key, int def) {
    if (!loaded) store_load();
    int i = find(key);
    return i < 0 ? def : tab[i].v;
}

static void persist(void) {
    mkdir(STORE_DIR, 0755);                 /* harmless if it exists */
    FILE *f = fopen(STORE_TMP, "w");
    if (!f) { fprintf(stderr, "store: cannot write %s\n", STORE_TMP); return; }
    fprintf(f, "# wolfbox own UI settings — not the stock config\n");
    for (int i = 0; i < n; i++) fprintf(f, "%s=%d\n", tab[i].k, tab[i].v);
    fflush(f);
    fsync(fileno(f));
    fclose(f);
    if (rename(STORE_TMP, STORE_FILE) != 0)  /* atomic swap */
        fprintf(stderr, "store: rename to %s failed\n", STORE_FILE);
}

void store_set_int(const char *key, int val) {
    if (!loaded) store_load();
    int i = find(key);
    if (i < 0) {
        if (n >= MAXK || strlen(key) >= KLEN) return;
        i = n++; snprintf(tab[i].k, KLEN, "%s", key);
    } else if (tab[i].v == val) {
        return;                              /* no change -> no write */
    }
    tab[i].v = val;
    persist();
}
