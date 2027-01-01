/*
 * ww_mailbox.h - addresses and commands shared with the 8088 modules
 * (module8088/dump.asm). Keep the two in step.
 */
#ifndef WW_MAILBOX_H
#define WW_MAILBOX_H

/* Offsets inside the 32 KB window at 0x80000 */
#define WW_MB_CMD   0x7F00u   /* 8088 writes a command byte            */
#define WW_MB_ARG   0x7F01u   /* 8088 writes argument bytes            */
#define WW_MB_DATA  0x7F02u   /* 8088 writes data bytes                */
#define WW_MB_FLOW  0x7F10u   /* 8088 reads: 00 = wait, anything else = go */

/* Commands */
#define WW_CMD_BEGIN        'B'   /* arg: boot-mode byte (AL at entry)     */
#define WW_CMD_REGION       'R'   /* args: seg lo, seg hi, paras lo, hi    */
#define WW_CMD_REGION_END   'E'   /* arg: 8-bit sum of the region          */
#define WW_CMD_FLOW_TIMEOUT 'T'   /* 8088 gave up waiting on FLOW          */
#define WW_CMD_DONE         'Z'

#endif
