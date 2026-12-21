#ifndef LRP_BASE_H
#define LRP_BASE_H

/*
 * One echo on this machine. The other side may store the same echo in
 * another format: the snapshot carries a MSGID, not a message number
 * and not a base type. Squish and JAM are a pair of files next to the
 * stem. Msg is the stem used as a directory of N.msg files, which is
 * how HPT and GoldED both name that area. Two of those at one stem are
 * refused, because either lastread could be the one GoldED is showing.
 */

#include "jam.h"
#include "msg.h"

enum {
    BASE_SQUISH = 1,
    BASE_JAM = 2,
    BASE_MSG = 3
};

typedef struct Base {
    int kind;
    Sq sq;
    Jam jam;
    Msg msg;
} Base;

/* 0 opened, 1 busy, 2 no base is on disk, -1 error (including more
 * than one format present). */
int base_open(Base *b, const char *stem, int squishuser, const char *jamuser,
    int msguser, int exclusive);
void base_close(Base *b);

int base_read_lastread(Base *b, uint32_t *msgno, int64_t *mtime);
int base_write_lastread(Base *b, uint32_t msgno);
int base_lastread_zero_reason(Base *b, char *out, size_t cap);
int base_msgid_of(Base *b, uint32_t msgno, char *msgid_out, size_t cap, int64_t *date);
int base_find_msgid(Base *b, const char *msgid, int64_t target_date, SqHit *hit);

/* 1 when a Squish pair, a JAM pair, or a Msg directory is here, 0 when
 * the parent directory exists but none of them does, -1 when the path
 * is empty or its parent directory is missing (an unmounted drive). */
int base_present(const char *stem);

#endif
