#include "cardv.h"
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>

static int qid = -1;

struct cardv_msg {
    long mtype;        /* always 1 */
    int  code;
    int  len;
    char data[128];
};

int cardv_open(void) {
    key_t k = ftok("/tmp/Cardv_Recv", 0x112);
    if (k == (key_t)-1) { perror("ftok /tmp/Cardv_Recv"); return -1; }
    qid = msgget(k, 0);          /* attach to the queue cardv already created */
    if (qid < 0) { perror("msgget"); return -1; }
    fprintf(stderr, "cardv: queue key=%#x qid=%d\n", (unsigned)k, qid);
    return 0;
}

int cardv_send(int code, const void *data, int len) {
    if (qid < 0) {
        fprintf(stderr, "cardv: NOT CONNECTED — cmd %#x dropped (no queue)\n", code);
        return -1;
    }
    if (len < 0) len = 0;
    if (len > (int)sizeof(((struct cardv_msg *)0)->data)) len = sizeof(((struct cardv_msg *)0)->data);
    struct cardv_msg m;
    m.mtype = 1; m.code = code; m.len = len;
    if (len && data) memcpy(m.data, data, len);
    int r = msgsnd(qid, &m, 8 + len, 0);   /* msgsz = code(4)+len(4)+data(len) */
    if (r < 0) fprintf(stderr, "cardv: msgsnd(cmd %#x) FAILED: %m\n", code);
    return r;
}
