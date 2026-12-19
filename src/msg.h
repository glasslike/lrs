#ifndef LRP_MSG_H
#define LRP_MSG_H

/*
 * Fido *.MSG area, the way GoldED reads it.
 *
 * HPT calls this base Msg (-b Msg, SMAPI MSGTYPE_SDM) and stores one
 * message per file in a directory. GoldED calls the same directory a
 * Fido area and will open it as Opus (the default, FIDOMSGTYPE OPUS)
 * or as FTS-1. FTS-0001 calls the file a stored message, not Opus.
 * The two header readings differ only in bytes 176-183: Opus and HPT
 * keep two DOS date stamps there, FTS-0001 keeps optional zone and
 * point. The lastread file is the same either way, and so is the
 * MSGID, which lives in the text after the 190-byte header.
 *
 * GoldED's cursor is FIDOLASTREAD, compiled default "lastread", one
 * little-endian word per user at FIDOUSERNO * 2. The word is the
 * message number, which is the file name: 5 means 5.msg. lrs updates
 * that word and does not touch 1.msg. GoldED and SMAPI keep the high
 * water in 1.msg's reply field; that stays with the editor and the
 * tosser, the same way Squish high-water and JAM HighReadMsg do.
 *
 * A message number does not fit in that word past 65535. GoldED casts
 * the number to a word on the way out, and HPT's SDM index does the
 * same, so a file outside 1..65535 is not part of this area.
 */

#include "squish.h"

#define MSG_HDR_BYTES 190

typedef struct Msg {
    char base[LRP_PATH];
    /* The lastread file GoldED actually has, or the default name when
     * the area has none yet. The write goes to this path so a second
     * file is not created beside LASTREAD on a case-sensitive disk. */
    char lr_path[LRP_PATH];
    int user;
    int exclusive;
    FILE *lock;
} Msg;

/* 1 when dir is a *.MSG area: a directory that already holds a
 * numbered .msg file or GoldED's lastread. 0 when it is not. -1 when
 * the directory cannot be listed. */
int msg_area(const char *dir);

/* 0 opened, 1 someone else holds the lastread, 2 dir is not a *.MSG
 * area, -1 any other error. */
int msg_open(Msg *m, const char *dir, int user, int exclusive);
void msg_close(Msg *m);

int msg_read_lastread(Msg *m, uint32_t *msgno, int64_t *mtime);
int msg_write_lastread(Msg *m, uint32_t msgno);
int msg_lastread_zero_reason(Msg *m, char *out, size_t cap);

int msg_msgid_of(Msg *m, uint32_t msgno, char *msgid_out, size_t cap, int64_t *date);
int msg_find_msgid(Msg *m, const char *msgid, int64_t target_date, SqHit *hit);

#endif
