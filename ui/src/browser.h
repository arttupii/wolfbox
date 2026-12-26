/* browser.h — recording file browser (v1: filesystem scan, no vendor libs).
 * Scans the SD card for video clips, newest first. Playback is a later stage;
 * for now it lists clips (timestamp + lock mark) and reports the selected path. */
#ifndef BROWSER_H
#define BROWSER_H

#define BR_MAX   400
#define BR_PATH  160

void browser_scan(void);                 /* (re)scan the card; sorts newest-first */
int  browser_count(void);
const char *browser_label(int i);        /* "MM-DD HH:MM:SS", or "" if out of range */
const char *browser_path(int i);         /* full path, or "" */
int  browser_locked(int i);              /* 1 if the clip looks protected */

#endif
