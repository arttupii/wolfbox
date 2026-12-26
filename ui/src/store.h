/* store.h — our OWN persistent UI settings, kept in our own file.
 *
 * File: /customer/wolfbox/ui.ini  (own subdir on the writable UBIFS partition).
 * We NEVER touch or replace the stock config (/misc/config.ini) or nvconf —
 * this is a separate file we create ourselves. Simple "key=int" lines, rewritten
 * atomically (temp + rename) so a crash can't corrupt it.
 */
#ifndef STORE_H
#define STORE_H

void store_load(void);                       /* read our ini into memory (once, at start) */
int  store_get_int(const char *key, int def);/* value, or def if absent */
void store_set_int(const char *key, int val);/* update + persist atomically */

#endif
