/* cardv.h — talk to the running cardv via its System V message queue.
 * Transport reversed from libIPC_msg (IPC_MsgToCardv_SendMsg):
 *   ftok("/tmp/Cardv_Recv", 0x112) -> msgget -> msgsnd
 *   msg = { long mtype=1; int32 code; int32 len; char data[len]; }, msgsz = 8+len
 */
#ifndef CARDV_H
#define CARDV_H
int cardv_open(void);                              /* attach to cardv's queue; 0 or -1 */
int cardv_send(int code, const void *data, int len); /* send a command code; 0 or -1 */

/* known codes */
#define CARDV_REC_ON     0x0301
#define CARDV_REC_OFF    0x0302
#define CARDV_CAPTURE    0x0401
#define CARDV_LOCK       0x0601
/* view selection (from app_pip_tpmoveX / onClick) — front/rear/both, TBD */
#define CARDV_VIEW_1     0x0a01
#define CARDV_VIEW_2     0x0a02
#define CARDV_VIEW_3     0x0a03
#define CARDV_VIEW_1F    0x0a1f
#define CARDV_VIEW_22    0x0a22
/* rear-view variants */
#define CARDV_REAR_FULL  0x0a04
#define CARDV_REAR_POS2  0x0a21
/* app_pip_tpmoveY:
 *   zoom mode (view[0x8c]==4 or carback): sends 0xa1e, data = ASCII "%d" of the
 *     target Y -> moves the rear-zoom crop up/down. THIS is the vertical pan.
 *   non-zoom: cycles 3 preview positions via 0xa1c / 0xa1d.
 */
#define CARDV_PAN_Y      0x0a1e   /* rear-zoom vertical pan; data = ascii int */
#define CARDV_PAN_A      0x0a1c
#define CARDV_PAN_B      0x0a1d
#endif
