/* cardv.h — talk to the running cardv via its System V message queue.
 * Transport reversed from libIPC_msg (IPC_MsgToCardv_SendMsg):
 *   ftok("/tmp/Cardv_Recv", 0x112) -> msgget -> msgsnd
 *   msg = { long mtype=1; int32 code; int32 len; char data[len]; }, msgsz = 8+len
 */
#ifndef CARDV_H
#define CARDV_H
int cardv_open(void);                              /* attach to cardv's queue; 0 or -1 */
int cardv_send(int code, const void *data, int len); /* send a command code; 0 or -1 */

/* known codes (verified from carimpl_VideoFunc_* in euiapp) */
#define CARDV_REC_ON     0x0301   /* StartRecording(true)  */
#define CARDV_REC_OFF    0x0302   /* StartRecording(false) */
#define CARDV_CAPTURE    0x0401   /* VideoFunc_Capture (photo) */
#define CARDV_LOCK       0x0601   /* EmergRecording / protect_switch */
#define CARDV_REVERSE    0x0a04   /* app_disp_small_carback base (rear-zoom carback) */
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
/* non-zoom (front/full) vertical. Reversed from euiapp app_pip_tpmoveY @0x57c14:
 * stock sprintf("%d")s the delta and sends it as the data payload (same transport
 * as 0xa1e). Confirmed working: send 0xa1c with a SIGNED ascii delta — direction
 * is the data sign, exactly like CARDV_PAN_Y. An EMPTY payload locks cardv into a
 * stuck front-zoom (our first bug); 0xa1d proved inert on-device (unused). */
#define CARDV_FY_UP      0x0a1c   /* front/full vertical, data = signed ascii int */
#define CARDV_FY_DN      0x0a1d   /* inert on this unit; kept for reference */
#endif
