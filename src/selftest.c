#include "base.h"
#include "lrpfile.h"
#include "state.h"
#include "sync.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <windows.h>
#define mkdir_one(p) _mkdir(p)
#define lrs_rmdir _rmdir
#define lrs_dup _dup
#define lrs_dup2 _dup2
#define lrs_close _close
#define lrs_fileno _fileno
#else
#include <sys/stat.h>
#include <unistd.h>
#define mkdir_one(p) mkdir((p), 0755)
#define lrs_rmdir rmdir
#define lrs_dup dup
#define lrs_dup2 dup2
#define lrs_close close
#define lrs_fileno fileno
#endif

static int g_fail;

static void expect(int cond, const char *what)
{
    if (!cond) {
        fprintf(stderr, "selftest fail: %s\n", what);
        g_fail++;
    }
}

static void put_u16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
}

static int write_bytes(const char *path, const unsigned char *b, size_t n)
{
    FILE *fp = fopen(path, "wb");
    if (!fp)
        return -1;
    if (fwrite(b, 1, n, fp) != n) {
        fclose(fp);
        return -1;
    }
    return fclose(fp);
}

/* One Squish message whose MSGID is not an FTN address, plus a second
 * message with two MSGID kludges so the first one is the identity. */
static int build_base(const char *dir)
{
    unsigned char sqd[2048];
    unsigned char sqi[24];
    unsigned char sql[8];
    const char *control1 = "\x01MSGID: <1187509996@ddt.demos.su> 93d75b8f\x01PID: lrs";
    const char *control2 = "\x01MSGID: FIRST 00000001\x01MSGID: SECOND 00000002";
    const char *text = "Hi";
    size_t c1 = strlen(control1) + 1;
    size_t c2 = strlen(control2) + 1;
    size_t tx = strlen(text) + 1;
    uint32_t off1 = 256;
    uint32_t tot1 = (uint32_t)(SQ_XMSG_BYTES + c1 + tx);
    uint32_t off2;
    uint32_t tot2;
    char path[LRP_PATH];
    unsigned char *frame;
    unsigned char *hdr;
    memset(sqd, 0, sizeof sqd);
    memset(sqi, 0, sizeof sqi);
    memset(sql, 0, sizeof sql);
    /* Area header the way hpt writes it: 256 bytes, two live messages,
     * frame header of 28. The index tail past num_msgs is not a message. */
    put_u16(sqd + 0, 256);
    wr_u32(sqd + 4, 2);
    put_u16(sqd + 130, 28);
    frame = sqd + off1;
    wr_u32(frame, SQ_FRAME_ID);
    wr_u32(frame + 12, tot1);
    wr_u32(frame + 16, tot1);
    wr_u32(frame + 20, (uint32_t)c1);
    put_u16(frame + 24, 0);
    hdr = frame + SQ_FRAME_BYTES;
    memcpy(hdr + 218, "19 Aug 97  12:00:00", 18);
    memcpy(hdr + SQ_XMSG_BYTES, control1, c1);
    memcpy(hdr + SQ_XMSG_BYTES + c1, text, tx);
    off2 = off1 + SQ_FRAME_BYTES + tot1;
    tot2 = (uint32_t)(SQ_XMSG_BYTES + c2 + tx);
    if (off2 + SQ_FRAME_BYTES + tot2 > sizeof sqd)
        return -1;
    frame = sqd + off2;
    wr_u32(frame, SQ_FRAME_ID);
    wr_u32(frame + 12, tot2);
    wr_u32(frame + 16, tot2);
    wr_u32(frame + 20, (uint32_t)c2);
    hdr = frame + SQ_FRAME_BYTES;
    memcpy(hdr + SQ_XMSG_BYTES, control2, c2);
    memcpy(hdr + SQ_XMSG_BYTES + c2, text, tx);
    wr_u32(sqi + 0, off1);
    wr_u32(sqi + 4, 1);
    wr_u32(sqi + 12, off2);
    wr_u32(sqi + 16, 2);
    wr_u32(sql, 5);
    if (path_join(path, sizeof path, dir, "echo.sqd") != 0)
        return -1;
    if (write_bytes(path, sqd, off2 + SQ_FRAME_BYTES + tot2) != 0)
        return -1;
    if (path_join(path, sizeof path, dir, "echo.sqi") != 0)
        return -1;
    if (write_bytes(path, sqi, 24) != 0)
        return -1;
    if (path_join(path, sizeof path, dir, "echo.sql") != 0)
        return -1;
    if (write_bytes(path, sql, 4) != 0)
        return -1;
    return 0;
}

/* qico BSO file stem inside the configured outbound. 203 is 0xCB and
 * 910 is 0x38E, so 2:203/910 is outbound/00cb038e.flo. A point adds
 * .pnt. The zone is not a directory suffix: 1:2/3 still lands in the
 * same outbound the config named. */
static void test_bso(void)
{
    char flo[LRP_PATH];
    char bsy[LRP_PATH];
    expect(bso_flo_bsy("D:/fido/outbound", "2:203/910",
            flo, sizeof flo, bsy, sizeof bsy) == 0, "bso node");
    expect(strcmp(flo, "D:/fido/outbound/00cb038e.flo") == 0, "node flo");
    expect(strcmp(bsy, "D:/fido/outbound/00cb038e.bsy") == 0, "node bsy");
    expect(bso_flo_bsy("D:/fido/outbound", "2:203/910.1",
            flo, sizeof flo, bsy, sizeof bsy) == 0, "bso point");
    expect(strcmp(flo, "D:/fido/outbound/00cb038e.pnt/00000001.flo") == 0, "point flo");
    expect(strcmp(bsy, "D:/fido/outbound/00cb038e.pnt/00000001.bsy") == 0, "point bsy");
    expect(bso_flo_bsy("D:/fido/outbound/", "1:2/3",
            flo, sizeof flo, bsy, sizeof bsy) == 0, "zone stays in outbound");
    expect(strcmp(flo, "D:/fido/outbound/00020003.flo") == 0, "zone flo");
    expect(strcmp(bsy, "D:/fido/outbound/00020003.bsy") == 0, "zone bsy");
}

static void test_decide(void)
{
    expect(next_snapshot_seq(0) == 1, "first snapshot number is 1");
    expect(next_snapshot_seq(7) == 8, "snapshot number grows");
    expect(next_snapshot_seq(9999999u) == 1, "snapshot number restarts after 9999999");
    expect(next_snapshot_seq(10000000u) == 1, "snapshot number past the end restarts");
    expect(decide_cursor(5, 3, 3, 0, 10, 20, "2:203/910", "2:203/910.1", 1) == DEC_IGNORE,
        "stale gen is ignored");
    expect(decide_cursor(0, 0, 2, 0, 0, 10, "2:203/910.1", "2:203/910", 0) == DEC_ACCEPT,
        "first snapshot initializes an area we have not published");
    expect(decide_cursor(5, 1, 2, 5, 10, 1, "2:203/910", "2:203/910.1", 1) == DEC_ACCEPT,
        "peer saw our latest gen");
    expect(decide_cursor(5, 0, 1, 0, 10, 40, "2:203/910", "2:203/910.1", 1) == DEC_KEEP,
        "server keeps its cursor against an unseen open");
    expect(decide_cursor(5, 0, 1, 0, 40, 10, "2:203/910", "2:203/910.1", 1) == DEC_KEEP,
        "server keeps a newer cursor against an older unseen open");
    expect(decide_cursor(5, 0, 1, 0, 40, 10, "2:203/910.1", "2:203/910", 0) == DEC_ACCEPT,
        "downlink takes the server even when the local open is newer");
    expect(decide_cursor(1, 1, 2, 0, 40, 10, "2:203/910.1", "2:203/910", 0) == DEC_KEEP,
        "point already in sync keeps a newer cursor the server has not seen");
    expect(decide_cursor(1, 1, 2, 0, 10, 40, "2:203/910.1", "2:203/910", 0) == DEC_ACCEPT,
        "point already in sync takes a newer unseen server cursor");
    expect(decide_cursor(5, 2, 4, 2, 10, 30, "2:203/910", "2:203/910.1", 1) == DEC_ACCEPT,
        "later remote session wins a conflict");
    expect(decide_cursor(5, 2, 4, 2, 40, 30, "2:203/910", "2:203/910.1", 0) == DEC_KEEP,
        "later local session keeps the cursor");
    expect(decide_cursor(5, 2, 4, 2, 10, 10, "2:203/910", "2:203/910.1", 0) == DEC_ACCEPT,
        "equal time, greater address wins");
    expect(decide_cursor(5, 2, 4, 2, 10, 10, "2:203/910.1", "2:203/910", 1) == DEC_KEEP,
        "equal time, smaller address loses");
}

static void test_lrp_text(void)
{
    LrpFile in, out;
    LrpArea a;
    char *text;
    memset(&in, 0, sizeof in);
    memset(&a, 0, sizeof a);
    snprintf(in.from, sizeof in.from, "%s", "2:203/910.1");
    snprintf(a.tag, sizeof a.tag, "%s", "RU.GOLDED");
    snprintf(a.msgid, sizeof a.msgid, "%s", "<1187509996@ddt.demos.su> 93d75b8f");
    a.date = ymd_hms_unix(1997, 8, 19, 12, 0, 0);
    a.gen = 14;
    a.seen = 9;
    a.updated = ymd_hms_unix(2026, 10, 30, 17, 40, 12);
    expect(lrp_file_add(&in, &a) == 0, "add area");
    text = lrp_file_format(&in);
    expect(text != NULL, "format");
    expect(lrp_file_parse(text, &out) == 0, "parse");
    expect(strcmp(out.from, "2:203/910.1") == 0, "from");
    expect(out.n == 1, "one area");
    expect(strcmp(out.area[0].msgid, "<1187509996@ddt.demos.su> 93d75b8f") == 0, "opaque msgid");
    expect(out.area[0].gen == 14 && out.area[0].seen == 9, "gens");
    expect(out.area[0].date == a.date, "message date");
    expect(out.area[0].request == 0, "cursor is not a request");
    free(text);
    lrp_file_free(&out);
    in.area[0].request = 1;
    in.area[0].gen = 0;
    text = lrp_file_format(&in);
    expect(text && strstr(text, "\"lrp\": 2") != NULL, "json snapshot");
    expect(text && strstr(text, "\"request\":1") != NULL, "request field");
    expect(lrp_file_parse(text, &out) == 0 && out.n == 1 && out.area[0].request == 1,
        "request roundtrip");
    free(text);
    lrp_file_free(&out);
    /* A quote, a backslash and a newline must survive as one msgid. */
    snprintf(in.area[0].msgid, sizeof in.area[0].msgid, "say \"hi\" \\ next\nline");
    text = lrp_file_format(&in);
    expect(lrp_file_parse(text, &out) == 0 && out.n == 1
        && strcmp(out.area[0].msgid, "say \"hi\" \\ next\nline") == 0,
        "msgid escapes roundtrip");
    free(text);
    lrp_file_free(&in);
    lrp_file_free(&out);
    expect(lrp_file_parse(
            "LRP 2\nfrom 2:203/910\necho RU.GOLDED gen=1 seen=0 date=- updated=- msgid=abc def\n",
            &out) != 0,
        "line snapshot is not a snapshot");
    lrp_file_free(&out);
}

/* The state file is the same JSON string rules as a snapshot. A quote
 * and a newline in a MSGID must come back as the same bytes. */
static int keep_golded(const char *tag, void *ctx)
{
    (void)ctx;
    return strcmp(tag, "RU.GOLDED") == 0;
}

static void test_state(void)
{
    State st;
    State back;
    StArea *a;
    char *text;
    const char *path = "lrs-selftest/state.json";
    mkdir_one("lrs-selftest");
    memset(&st, 0, sizeof st);
    memset(&back, 0, sizeof back);
    st.sendseq = 7;
    snprintf(st.queued, sizeof st.queued, "%s", "c0000007.lrs");
    a = state_area(&st, "RU.GOLDED");
    expect(a != NULL, "state area");
    if (!a)
        return;
    snprintf(a->msgid, sizeof a->msgid, "say \"hi\" \\ next\nline");
    a->date = ymd_hms_unix(1997, 8, 19, 12, 0, 0);
    a->msgno = 3;
    a->gen = 4;
    a->seen = 2;
    a->peergen = 2;
    a->updated = ymd_hms_unix(2026, 10, 30, 17, 40, 12);
    a->pending = 1;
    snprintf(a->pend_msgid, sizeof a->pend_msgid, "%s", "pend \"x\"");
    a->pend_date = a->date;
    a->pend_gen = 9;
    a->pend_seen = 8;
    a->pend_updated = a->updated;
    snprintf(a->pend_from, sizeof a->pend_from, "%s", "2:203/910");
    a->hold = 1;
    a->ask = 1;
    a->asked = 1;
    a->reply = 1;
    expect(state_save(path, &st) == 0, "save state");
    text = read_all(path, NULL);
    expect(text && strstr(text, "\"lrs\": 1") != NULL, "state is json");
    expect(text && strstr(text, "sendseq ") == NULL, "state is not the line form");
    free(text);
    expect(state_load(path, &back) == 0, "load state");
    expect(back.sendseq == 7, "sendseq");
    expect(strcmp(back.queued, "c0000007.lrs") == 0, "queued name");
    expect(back.n == 1, "one stored area");
    if (back.n == 1) {
        StArea *b = &back.area[0];
        expect(strcmp(b->tag, "RU.GOLDED") == 0, "state tag");
        expect(strcmp(b->msgid, "say \"hi\" \\ next\nline") == 0, "state msgid escapes");
        expect(b->date == a->date && b->updated == a->updated, "state times");
        expect(b->msgno == 3 && b->gen == 4 && b->seen == 2 && b->peergen == 2, "state counters");
        expect(b->pending == 1 && strcmp(b->pend_msgid, "pend \"x\"") == 0, "pending msgid");
        expect(b->pend_gen == 9 && b->pend_seen == 8 && strcmp(b->pend_from, "2:203/910") == 0,
            "pending cursor");
        expect(b->hold == 1 && b->ask == 1 && b->asked == 1 && b->reply == 1, "state flags");
    }
    state_free(&st);
    state_free(&back);
    expect(state_load("lrs-selftest/no-such-state", &back) == 0 && back.n == 0,
        "missing state is empty");
    state_free(&back);
    expect(write_atomic("lrs-selftest/old.state", "sendseq 1\nqueued c0000001.lrs\n") == 0,
        "write a line state");
    expect(state_load("lrs-selftest/old.state", &back) != 0, "line state is not read");
    state_free(&back);
    memset(&st, 0, sizeof st);
    expect(state_area(&st, "RU.GOLDED") != NULL && state_area(&st, "gone") != NULL,
        "two state echoes");
    state_prune(&st, keep_golded, NULL);
    expect(st.n == 1 && strcmp(st.area[0].tag, "RU.GOLDED") == 0,
        "state drops an echo that left the config");
    state_free(&st);
}

static void test_squish(void)
{
    char dir[LRP_PATH];
    char base[LRP_PATH];
    Sq sq;
    char msgid[LRP_MSGID];
    int64_t date = -1;
    uint32_t msgno = 0;
    SqHit hit;
    snprintf(dir, sizeof dir, "lrs-selftest");
    mkdir_one(dir);
    expect(build_base(dir) == 0, "build base");
    expect(path_join(base, sizeof base, dir, "echo") == 0, "base path");
    expect(sq_open(&sq, base, 0, 0) == 0, "open");
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0, "read sql");
    expect(msgno == 5, "sql slot is 5");
    expect(sq_msgid_of(&sq, 1, msgid, sizeof msgid, &date) == 0, "msgid of 1");
    expect(strcmp(msgid, "<1187509996@ddt.demos.su> 93d75b8f") == 0, "angle msgid");
    expect(date > 0, "ftsc date");
    expect(sq_msgid_of(&sq, 2, msgid, sizeof msgid, NULL) == 0, "msgid of 2");
    expect(strcmp(msgid, "FIRST 00000001") == 0, "first MSGID wins");
    memset(&hit, 0, sizeof hit);
    expect(sq_find_msgid(&sq, "<1187509996@ddt.demos.su> 93d75b8f", date, &hit) == 0, "find");
    expect(hit.found && hit.msgno == 1, "found msg 1");
    expect(sq_write_lastread(&sq, 2) == 0, "write sql");
    sq_close(&sq);
    expect(sq_open(&sq, base, 0, 0) == 0, "reopen");
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 2, "sql updated");
    sq_close(&sq);
    expect(sq_open(&sq, base, 1, 0) == 0, "user 1");
    expect(sq_write_lastread(&sq, 9) == 0, "write user 1");
    sq_close(&sq);
    expect(sq_open(&sq, base, 0, 0) == 0, "user 0 again");
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 2, "user 0 unchanged");
    sq_close(&sq);
    /* User 0 is 2 and user 1 is 9. The slot line is level 1, so a
     * threshold of 0 must not write it. */
    log_set_level(0);
    log_open("lrs-selftest/slots-off.log");
    expect(sq_open(&sq, base, 0, 0) == 0, "open with debug off");
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 2, "read with debug off");
    sq_close(&sq);
    log_close();
    {
        char *logged = read_all("lrs-selftest/slots-off.log", NULL);
        expect(!logged || strstr(logged, "slot ") == NULL, "level 0 does not list slots");
        expect(!logged || strstr(logged, "opened ") == NULL, "level 0 does not log the open");
        free(logged);
    }
    /* Level 1 lists both slots and stars the one this open returns.
     * The same run records the .sqd/.sqi probe, the open, and the
     * index read that names a MSGID. */
    log_set_level(1);
    log_open("lrs-selftest/slots.log");
    expect(base_present(base) == 1, "present while debugging");
    expect(sq_open(&sq, base, 0, 0) == 0, "open for slot log");
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 2, "slot log still returns user 0");
    expect(sq_msgid_of(&sq, 1, msgid, sizeof msgid, NULL) == 0, "msgid while debugging");
    sq_close(&sq);
    {
        Config cfg;
        FILE *fp = fopen("lrs-selftest/probe.conf", "wb");
        expect(fp != NULL, "create probe conf");
        if (fp) {
            fputs("address 2:203/910\n"
                  "peer 2:203/910.1\n"
                  "inbound lrs-selftest\n"
                  "outbound lrs-selftest\n"
                  "state lrs-selftest/x.state\n"
                  "echodir lrs-selftest\n", fp);
            fclose(fp);
        }
        expect(config_load("lrs-selftest/probe.conf", &cfg) == 0, "load probe conf");
        expect(config_adopt_area(&cfg, "echo") == 0, "adopt echo logs .sqd");
        expect(config_adopt_area(&cfg, "not-there") == 1, "missing .sqd is not added");
        expect(cmd_show(&cfg) == 0, "show while debugging");
        config_free(&cfg);
    }
    log_close();
    log_set_level(0);
    {
        char *logged = read_all("lrs-selftest/slots.log", NULL);
        expect(logged && strstr(logged, "slot 0, lastread 2 *") != NULL, "star on the selected slot");
        expect(logged && strstr(logged, "slot 1, lastread 9") != NULL, "second slot is listed");
        expect(logged && strstr(logged, ".sqd: found") != NULL, "probe finds .sqd");
        expect(logged && strstr(logged, ".sqi: found") != NULL, "probe finds .sqi");
        expect(logged && strstr(logged, "opened ") != NULL, "open is logged");
        expect(logged && strstr(logged, "header read") != NULL, "index read is logged");
        expect(logged && strstr(logged, "echo.sqd: found") != NULL, "lookup finds echo.sqd");
        expect(logged && strstr(logged, "not-there.sqd: no file") != NULL, "lookup reports a missing .sqd");
        expect(logged && strstr(logged, "echo  msg 2  ") != NULL, "show line is in the log");
        free(logged);
    }
}

/*
 * Exercise the boundary between an absent Squish lastread file and a
 * lastread file that exists but cannot be opened. Missing, empty, short,
 * and not-yet-created user slots all mean "before the first message".
 * An existing file hidden by a Windows sharing lock is different: treating
 * that I/O failure as msg 0 would make synchronization silently wait
 * forever while reporting that the file does not exist.
 */
static void test_squish_sql_states(void)
{
    const char *dir = "lrs-selftest/sql-states";
    const char *base = "lrs-selftest/sql-states/echo";
    const char *sql = "lrs-selftest/sql-states/echo.sql";
    unsigned char short_slot[3] = { 7, 0, 0 };
    unsigned char full_slot[4];
    char reason[LRP_LINE];
    Sq sq;
    uint32_t msgno;

    mkdir_one("lrs-selftest");
    mkdir_one(dir);
    expect(build_base(dir) == 0, "build sql states base");

    remove(sql);
    expect(sq_open(&sq, base, 0, 0) == 0, "open base with missing sql");
    msgno = 0xffffffffu;
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 0,
        "missing sql means before first");
    expect(sq_lastread_zero_reason(&sq, reason, sizeof reason) == 0
        && strstr(reason, "is missing") != NULL, "missing sql reason");
    sq_close(&sq);

    expect(write_bytes(sql, (const unsigned char *)"", 0) == 0, "write empty sql");
    expect(sq_open(&sq, base, 0, 0) == 0, "open base with empty sql");
    msgno = 0xffffffffu;
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 0,
        "empty sql means before first");
    expect(sq_lastread_zero_reason(&sq, reason, sizeof reason) == 0
        && strstr(reason, "is empty") != NULL, "empty sql reason");
    sq_close(&sq);

    expect(write_bytes(sql, short_slot, sizeof short_slot) == 0, "write short sql");
    expect(sq_open(&sq, base, 0, 0) == 0, "open base with short sql");
    msgno = 0xffffffffu;
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 0,
        "short sql means before first");
    expect(sq_lastread_zero_reason(&sq, reason, sizeof reason) == 0
        && strstr(reason, "absent or incomplete") != NULL, "short sql reason");
    sq_close(&sq);

    wr_u32(full_slot, 2);
    expect(write_bytes(sql, full_slot, sizeof full_slot) == 0, "write complete sql");
    expect(sq_open(&sq, base, 0, 0) == 0, "open base with complete sql");
    msgno = 0xffffffffu;
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 2,
        "complete sql returns selected slot");
    sq_close(&sq);

    expect(sq_open(&sq, base, 1, 0) == 0, "open base past last sql slot");
    msgno = 0xffffffffu;
    expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 0,
        "missing selected sql slot means before first");
    expect(sq_lastread_zero_reason(&sq, reason, sizeof reason) == 0
        && strstr(reason, "squishuser 1 slot") != NULL, "missing sql slot reason");
    sq_close(&sq);

#ifdef _WIN32
    {
        HANDLE lock = CreateFileA(sql, GENERIC_READ, 0, NULL, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, NULL);
        expect(lock != INVALID_HANDLE_VALUE, "lock existing sql without sharing");
        if (lock != INVALID_HANDLE_VALUE) {
            expect(sq_open(&sq, base, 0, 0) == 0, "open base while sql is locked");
            msgno = 0xffffffffu;
            expect(sq_read_lastread(&sq, &msgno, NULL) != 0,
                "locked existing sql is an error, not before first");
            sq_close(&sq);
            CloseHandle(lock);
        }

        /*
         * Read-only and hidden attributes do not prevent reading and must
         * not be confused with a sharing or access failure.
         */
        expect(SetFileAttributesA(sql, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN) != 0,
            "mark sql read-only and hidden");
        expect(sq_open(&sq, base, 0, 0) == 0, "open base with attributed sql");
        msgno = 0xffffffffu;
        expect(sq_read_lastread(&sq, &msgno, NULL) == 0 && msgno == 2,
            "read-only hidden sql remains readable");
        sq_close(&sq);
        expect(SetFileAttributesA(sql, FILE_ATTRIBUTE_NORMAL) != 0,
            "restore normal sql attributes");

    }
#endif

    /*
     * A directory with the expected name exists according to a path probe,
     * but it is not a readable lastread file. POSIX may allow fopen on a
     * directory and report the error only on the first read, while Windows
     * normally rejects the open itself; both paths must return an error.
     */
    expect(remove(sql) == 0, "remove sql before directory state");
    expect(mkdir_one(sql) == 0, "create directory named sql");
    expect(sq_open(&sq, base, 0, 0) == 0, "open base with sql directory");
    msgno = 0xffffffffu;
    expect(sq_read_lastread(&sq, &msgno, NULL) != 0,
        "sql directory is an error, not before first");
    sq_close(&sq);
    expect(lrs_rmdir(sql) == 0, "remove sql directory");
}

/* One JAM message, a deleted one, and an index hole. Lastread is stored
 * with GoldED's CRC (no final complement). Writing the cursor must
 * change only LastReadMsg. */
static int build_jam(const char *dir)
{
    unsigned char hdrinfo[1024];
    unsigned char msg[256];
    unsigned char idx[24];
    unsigned char last[16];
    char path[LRP_PATH];
    const char *kludge = "MSGID: NOT-THIS";
    const char *msgid = "jam-one";
    uint32_t sublen;
    uint32_t msg2;
    size_t n = 0;
    memset(hdrinfo, 0, sizeof hdrinfo);
    memset(msg, 0, sizeof msg);
    memset(idx, 0, sizeof idx);
    memcpy(hdrinfo, "JAM", 4);
    wr_u32(hdrinfo + 20, 1);
    memcpy(msg, "JAM", 4);
    put_u16(msg + 4, 1);
    sublen = 8 + (uint32_t)strlen(kludge) + 8 + (uint32_t)strlen(msgid);
    wr_u32(msg + 8, sublen);
    wr_u32(msg + 36, 800000000u);
    put_u16(msg + 76, 2000);
    wr_u32(msg + 80, (uint32_t)strlen(kludge));
    memcpy(msg + 84, kludge, strlen(kludge));
    n = 84 + strlen(kludge);
    put_u16(msg + n, 4);
    wr_u32(msg + n + 4, (uint32_t)strlen(msgid));
    memcpy(msg + n + 8, msgid, strlen(msgid));
    n += 8 + strlen(msgid);
    msg2 = (uint32_t)n;
    if (76 + n > sizeof msg)
        return -1;
    memcpy(msg + n, "JAM", 4);
    put_u16(msg + n + 4, 1);
    wr_u32(msg + n + 52, 0x80000000u);
    n += 76;
    wr_u32(idx + 0, 0);
    wr_u32(idx + 4, 1024);
    wr_u32(idx + 8, 0);
    wr_u32(idx + 12, 1024 + msg2);
    wr_u32(idx + 16, 0xffffffffu);
    wr_u32(idx + 20, 0xffffffffu);
    wr_u32(last + 0, ~jam_user_crc("Sysop"));
    wr_u32(last + 4, 7);
    wr_u32(last + 8, 1);
    wr_u32(last + 12, 99);
    if (path_join(path, sizeof path, dir, "jamecho.jhr") != 0)
        return -1;
    if (write_bytes(path, hdrinfo, 1024) != 0)
        return -1;
    {
        FILE *fp = fopen(path, "ab");
        if (!fp || fwrite(msg, 1, n, fp) != n) {
            if (fp)
                fclose(fp);
            return -1;
        }
        if (fclose(fp) != 0)
            return -1;
    }
    if (path_join(path, sizeof path, dir, "jamecho.jdx") != 0)
        return -1;
    if (write_bytes(path, idx, 24) != 0)
        return -1;
    if (path_join(path, sizeof path, dir, "jamecho.jlr") != 0)
        return -1;
    if (write_bytes(path, last, 16) != 0)
        return -1;
    return 0;
}

static void test_jam(void)
{
    char dir[LRP_PATH];
    char base[LRP_PATH];
    char path[LRP_PATH];
    Jam jam;
    Base b;
    unsigned char rec[16];
    char msgid[LRP_MSGID];
    int64_t date = -1;
    uint32_t msgno = 0;
    SqHit hit;
    snprintf(dir, sizeof dir, "lrs-selftest");
    mkdir_one(dir);
    expect(jam_user_crc("123456789") == 0xCBF43926u, "jam crc of 123456789");
    expect(build_jam(dir) == 0, "build jam");
    expect(path_join(base, sizeof base, dir, "jamecho") == 0, "jam path");
    expect(base_present(base) == 1, "jam base is present without squish files");
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open jam");
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 1, "golded crc matches");
    expect(jam_msgid_of(&jam, 1, msgid, sizeof msgid, &date) == 0, "jam msgid");
    expect(strcmp(msgid, "jam-one") == 0, "subfield msgid beats the kludge");
    expect(date == 800000000, "jam date");
    expect(jam_msgid_of(&jam, 2, msgid, sizeof msgid, NULL) != 0, "deleted is not a message");
    expect(jam_msgid_of(&jam, 3, msgid, sizeof msgid, NULL) != 0, "index hole is not a message");
    memset(&hit, 0, sizeof hit);
    expect(jam_find_msgid(&jam, "jam-one", date, &hit) == 0 && hit.found && hit.msgno == 1,
        "find jam msgid");
    expect(jam_write_lastread(&jam, 4) == 0, "write jam lastread");
    jam_close(&jam);
    expect(path_join(path, sizeof path, dir, "jamecho.jlr") == 0, "jlr path");
    {
        FILE *fp = fopen(path, "rb");
        expect(fp && fread(rec, 1, 16, fp) == 16, "read jlr back");
        if (fp)
            fclose(fp);
    }
    expect(rd_u32(rec) == ~jam_user_crc("Sysop"), "usercrc unchanged");
    expect(rd_u32(rec + 4) == 7, "userid unchanged");
    expect(rd_u32(rec + 8) == 4, "lastread updated");
    expect(rd_u32(rec + 12) == 99, "highread unchanged");
    expect(jam_open(&jam, base, "", 0) == 0, "open jam without a user");
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 4, "single record is used");
    jam_close(&jam);
    expect(base_open(&b, base, 0, "Sysop", 0, 0) == 0 && b.kind == BASE_JAM, "dispatch jam");
    base_close(&b);
    expect(path_join(base, sizeof base, dir, "echo") == 0, "squish still there");
    expect(base_open(&b, base, 0, "", 0, 0) == 0 && b.kind == BASE_SQUISH, "dispatch squish");
    base_close(&b);
    expect(path_join(base, sizeof base, dir, "both") == 0, "both path");
    expect(path_join(path, sizeof path, dir, "both.sqd") == 0, "both sqd");
    expect(write_bytes(path, (const unsigned char *)"x", 1) == 0, "write both sqd");
    expect(path_join(path, sizeof path, dir, "both.sqi") == 0, "both sqi");
    expect(write_bytes(path, (const unsigned char *)"x", 1) == 0, "write both sqi");
    expect(path_join(path, sizeof path, dir, "both.jhr") == 0, "both jhr");
    expect(write_bytes(path, (const unsigned char *)"x", 1) == 0, "write both jhr");
    expect(path_join(path, sizeof path, dir, "both.jdx") == 0, "both jdx");
    expect(write_bytes(path, (const unsigned char *)"x", 1) == 0, "write both jdx");
    expect(base_open(&b, base, 0, "Sysop", 0, 0) == -1, "both formats are refused");
    wr_u32(rec, jam_user_crc("Other"));
    wr_u32(rec + 4, 2);
    wr_u32(rec + 8, 3);
    wr_u32(rec + 12, 3);
    expect(path_join(path, sizeof path, dir, "jamecho.jlr") == 0, "jlr again");
    {
        FILE *fp = fopen(path, "ab");
        expect(fp && fwrite(rec, 1, 16, fp) == 16, "second user");
        if (fp)
            fclose(fp);
    }
    expect(path_join(base, sizeof base, dir, "jamecho") == 0, "back to the jam base");
    expect(jam_open(&jam, base, "", 0) == 0, "open two users");
    expect(jam_read_lastread(&jam, &msgno, NULL) == -2, "two users are not guessed");
    jam_close(&jam);
    expect(jam_open(&jam, base, "Other", 0) == 0, "open the second user");
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 3, "named user");
    jam_close(&jam);
    expect(path_join(base, sizeof base, dir, "jamnew") == 0, "new jam path");
    expect(path_join(path, sizeof path, dir, "jamnew.jhr") == 0, "new jhr");
    expect(write_bytes(path, (const unsigned char *)"JAM", 4) == 0, "stub jhr");
    {
        unsigned char info[1024];
        FILE *fp;
        memset(info, 0, sizeof info);
        memcpy(info, "JAM", 4);
        wr_u32(info + 20, 1);
        fp = fopen(path, "wb");
        expect(fp && fwrite(info, 1, 1024, fp) == 1024, "new jam header");
        if (fp)
            fclose(fp);
    }
    expect(path_join(path, sizeof path, dir, "jamnew.jdx") == 0, "new jdx");
    expect(write_bytes(path, (const unsigned char *)"", 0) == 0, "empty index");
    expect(path_join(path, sizeof path, dir, "jamnew.jlr") == 0, "clear a previous jlr");
    remove(path);
    expect(jam_open(&jam, base, "", 0) == 0, "open unread without a user");
    expect(jam_write_lastread(&jam, 1) == -2, "missing user defers the write");
    jam_close(&jam);
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open jam with no lastread");
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 0, "unread area");
    expect(jam_write_lastread(&jam, 2) == 0, "create lastread");
    jam_close(&jam);
    expect(path_join(path, sizeof path, dir, "jamnew.jlr") == 0, "created jlr");
    {
        FILE *fp = fopen(path, "rb");
        expect(fp && fread(rec, 1, 16, fp) == 16, "read created jlr");
        if (fp)
            fclose(fp);
    }
    expect(rd_u32(rec) == ~jam_user_crc("Sysop"), "new record uses golded crc");
    expect(rd_u32(rec + 8) == 2 && rd_u32(rec + 12) == 0, "new lastread, highread stays 0");
    /* jamecho has two live .jlr records. Level 1 lists both and stars
     * the one this open returns, and records the header read. */
    log_set_level(1);
    log_open("lrs-selftest/jam.log");
    expect(path_join(base, sizeof base, dir, "jamecho") == 0, "jam log base");
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open jam for the log");
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 4, "read jam for the log");
    expect(jam_msgid_of(&jam, 1, msgid, sizeof msgid, NULL) == 0, "jam msgid for the log");
    jam_close(&jam);
    log_close();
    log_set_level(0);
    {
        char *logged = read_all("lrs-selftest/jam.log", NULL);
        expect(logged && strstr(logged, "opened ") != NULL, "jam open is logged");
        expect(logged && strstr(logged, "header read") != NULL, "jam header read is logged");
        expect(logged && strstr(logged, "record 0, lastread 4 *") != NULL, "star on the selected jam record");
        expect(logged && strstr(logged, "record 1, lastread 3") != NULL, "second jam record is listed");
        free(logged);
    }
}

/*
 * JAM uses a separate .jlr array for reader records. Its absence and a
 * record that has not been created yet both mean msg 0, but access
 * failures must stop the read just as they do for a Squish .sql.
 */
static void test_jam_jlr_states(void)
{
    const char *dir = "lrs-selftest/jlr-states";
    const char *base = "lrs-selftest/jlr-states/jamecho";
    const char *jlr = "lrs-selftest/jlr-states/jamecho.jlr";
    unsigned char short_record[15];
    char reason[LRP_LINE];
    Jam jam;
    uint32_t msgno;

    memset(short_record, 0, sizeof short_record);
    mkdir_one("lrs-selftest");
    mkdir_one(dir);
    expect(build_jam(dir) == 0, "build jlr states base");

    remove(jlr);
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open JAM with missing jlr");
    msgno = 0xffffffffu;
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 0,
        "missing jlr means before first");
    expect(jam_lastread_zero_reason(&jam, reason, sizeof reason) == 0
        && strstr(reason, "is missing") != NULL, "missing jlr reason");
    jam_close(&jam);

    expect(write_bytes(jlr, (const unsigned char *)"", 0) == 0, "write empty jlr");
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open JAM with empty jlr");
    msgno = 0xffffffffu;
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 0,
        "empty jlr means before first");
    expect(jam_lastread_zero_reason(&jam, reason, sizeof reason) == 0
        && strstr(reason, "is empty") != NULL, "empty jlr reason");
    jam_close(&jam);

    expect(write_bytes(jlr, short_record, sizeof short_record) == 0, "write short jlr");
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open JAM with short jlr");
    msgno = 0xffffffffu;
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 0,
        "short jlr has no complete reader record");
    expect(jam_lastread_zero_reason(&jam, reason, sizeof reason) == 0
        && strstr(reason, "no complete JAM lastread record") != NULL,
        "short jlr reason");
    jam_close(&jam);

    expect(build_jam(dir) == 0, "restore complete jlr");
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open JAM with complete jlr");
    msgno = 0xffffffffu;
    expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 1,
        "complete jlr returns selected record");
    jam_close(&jam);

#ifdef _WIN32
    {
        HANDLE lock = CreateFileA(jlr, GENERIC_READ, 0, NULL, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, NULL);
        expect(lock != INVALID_HANDLE_VALUE, "lock existing jlr without sharing");
        if (lock != INVALID_HANDLE_VALUE) {
            expect(jam_open(&jam, base, "Sysop", 0) == 0, "open JAM while jlr is locked");
            msgno = 0xffffffffu;
            expect(jam_read_lastread(&jam, &msgno, NULL) != 0,
                "locked existing jlr is an error, not before first");
            jam_close(&jam);
            CloseHandle(lock);
        }

        expect(SetFileAttributesA(jlr, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN) != 0,
            "mark jlr read-only and hidden");
        expect(jam_open(&jam, base, "Sysop", 0) == 0, "open JAM with attributed jlr");
        msgno = 0xffffffffu;
        expect(jam_read_lastread(&jam, &msgno, NULL) == 0 && msgno == 1,
            "read-only hidden jlr remains readable");
        jam_close(&jam);
        expect(SetFileAttributesA(jlr, FILE_ATTRIBUTE_NORMAL) != 0,
            "restore normal jlr attributes");
    }
#endif

    /*
     * As with .sql, opening a directory may fail immediately or only when
     * the C library tries to read its first record.
     */
    expect(remove(jlr) == 0, "remove jlr before directory state");
    expect(mkdir_one(jlr) == 0, "create directory named jlr");
    expect(jam_open(&jam, base, "Sysop", 0) == 0, "open JAM with jlr directory");
    msgno = 0xffffffffu;
    expect(jam_read_lastread(&jam, &msgno, NULL) != 0,
        "jlr directory is an error, not before first");
    jam_close(&jam);
    expect(lrs_rmdir(jlr) == 0, "remove jlr directory");
}

static void test_log(void)
{
    char path[LRP_PATH];
    char *text;
    Config cfg;
    FILE *fp;
    const char *conf = "lrs-selftest/debuglog.conf";
    snprintf(path, sizeof path, "lrs-selftest/lrs.log");
    remove(path);
    log_open(path);
    log_msg("log probe");
    log_close();
    text = read_all(path, NULL);
    expect(text && strstr(text, "log probe") != NULL, "log file received the line");
    free(text);
    fp = fopen(conf, "wb");
    expect(fp != NULL, "create debuglog conf");
    if (!fp)
        return;
    fputs("address 2:203/910\n"
          "peer 2:203/910.1\n"
          "inbound lrs-selftest\n"
          "outbound lrs-selftest\n"
          "state lrs-selftest/x.state\n"
          "echodir lrs-selftest/echos\n"
          "debuglog\n", fp);
    fclose(fp);
    expect(config_load(conf, &cfg) == 0 && cfg.debuglog == LRS_DEBUG_MAX, "bare debuglog is the maximum");
    config_free(&cfg);
    fp = fopen(conf, "wb");
    expect(fp != NULL, "create debuglog yes conf");
    if (!fp)
        return;
    fputs("address 2:203/910\n"
          "peer 2:203/910.1\n"
          "inbound lrs-selftest\n"
          "outbound lrs-selftest\n"
          "state lrs-selftest/x.state\n"
          "echodir lrs-selftest/echos\n"
          "debuglog yes\n", fp);
    fclose(fp);
    expect(config_load(conf, &cfg) == 0 && cfg.debuglog == LRS_DEBUG_MAX, "debuglog yes is the maximum");
    config_free(&cfg);
    fp = fopen(conf, "wb");
    expect(fp != NULL, "create debuglog level conf");
    if (!fp)
        return;
    fputs("address 2:203/910\n"
          "peer 2:203/910.1\n"
          "inbound lrs-selftest\n"
          "outbound lrs-selftest\n"
          "state lrs-selftest/x.state\n"
          "echodir lrs-selftest/echos\n"
          "debuglog 2\n", fp);
    fclose(fp);
    expect(config_load(conf, &cfg) == 0 && cfg.debuglog == 2, "debuglog level is kept");
    config_free(&cfg);
    fp = fopen(conf, "wb");
    expect(fp != NULL, "create debuglog off conf");
    if (!fp)
        return;
    fputs("address 2:203/910\n"
          "peer 2:203/910.1\n"
          "inbound lrs-selftest\n"
          "outbound lrs-selftest\n"
          "state lrs-selftest/x.state\n"
          "echodir lrs-selftest/echos\n"
          "debuglog no\n", fp);
    fclose(fp);
    expect(config_load(conf, &cfg) == 0 && cfg.debuglog == 0, "debuglog no is off");
    config_free(&cfg);
    /* A line is written only when the threshold is at least the line's
     * own level. Level 0 hides both, level 1 shows only the first. */
    remove("lrs-selftest/levels.log");
    log_set_level(0);
    log_open("lrs-selftest/levels.log");
    log_debug(1, "marker-one");
    log_close();
    log_set_level(1);
    log_open("lrs-selftest/levels.log");
    log_debug(1, "marker-one");
    log_debug(2, "marker-two");
    log_close();
    log_set_level(2);
    log_open("lrs-selftest/levels.log");
    log_debug(2, "marker-two");
    log_close();
    log_set_level(0);
    text = read_all("lrs-selftest/levels.log", NULL);
    {
        char *hit = text ? strstr(text, "marker-one") : NULL;
        expect(hit && strstr(hit + 1, "marker-one") == NULL, "level 1 is shown once, and not at 0");
        hit = text ? strstr(text, "marker-two") : NULL;
        expect(hit && strstr(hit + 1, "marker-two") == NULL, "level 2 stays hidden until the threshold reaches it");
    }
    free(text);
    /* Debug is a log-file line. The screen keeps ordinary messages
     * and must not gain the debug ones. */
    {
        int saved = lrs_dup(lrs_fileno(stderr));
        char *screen;
        char *logged;
        expect(saved >= 0, "save stderr");
        fflush(stderr);
        expect(freopen("lrs-selftest/stderr.txt", "w", stderr) != NULL, "capture stderr");
        remove("lrs-selftest/screen.log");
        log_set_level(1);
        log_open("lrs-selftest/screen.log");
        log_msg("visible-line");
        log_debug(1, "hidden-debug");
        log_close();
        log_set_level(0);
        fflush(stderr);
        lrs_dup2(saved, lrs_fileno(stderr));
        lrs_close(saved);
        clearerr(stderr);
        screen = read_all("lrs-selftest/stderr.txt", NULL);
        logged = read_all("lrs-selftest/screen.log", NULL);
        expect(screen && strstr(screen, "visible-line") != NULL, "ordinary line stays on the screen");
        expect(!screen || strstr(screen, "hidden-debug") == NULL, "debug stays off the screen");
        expect(logged && strstr(logged, "hidden-debug") != NULL, "debug reaches the log file");
        free(screen);
        free(logged);
    }
}

static void test_areas(void)
{
    Config cfg;
    char *text;
    FILE *fp;
    const char *conf = "lrs-selftest/areas.conf";
    mkdir_one("lrs-selftest");
    mkdir_one("lrs-selftest/echos");
    fp = fopen("lrs-selftest/echos/ru.qico.sqd", "wb");
    expect(fp != NULL, "create ru.qico.sqd");
    if (fp)
        fclose(fp);
    fp = fopen("lrs-selftest/echos/extra.sqd", "wb");
    expect(fp != NULL, "create extra.sqd");
    if (fp)
        fclose(fp);
    fp = fopen("lrs-selftest/echos/more.sqd", "wb");
    expect(fp != NULL, "create more.sqd");
    if (fp)
        fclose(fp);
    fp = fopen(conf, "wb");
    expect(fp != NULL, "create areas.conf");
    if (!fp)
        return;
    fputs("address 2:203/910\n"
          "peer 2:203/910.1\n"
          "inbound lrs-selftest\n"
          "outbound lrs-selftest\n"
          "state lrs-selftest/x.state\n"
          "echodir lrs-selftest/echos\n"
          "echoarea ru.qico\n"
          "echoarea OTHER lrs-selftest/explicit\n", fp);
    fclose(fp);
    expect(config_load(conf, &cfg) == 0, "load areas");
    expect(cfg.n == 2, "two configured areas");
    expect(strcmp(cfg.area[0].path, "lrs-selftest/echos/ru.qico") == 0, "short area path");
    expect(strcmp(cfg.area[1].path, "lrs-selftest/explicit") == 0, "explicit area path");
    config_free(&cfg);
    expect(config_load(conf, &cfg) == 0, "reload areas");
    expect(config_adopt_area(&cfg, "extra") == 0, "adopt extra");
    expect(cfg.n == 3, "adopt grew the list");
    expect(strcmp(cfg.area[2].path, "lrs-selftest/echos/extra") == 0, "adopted path");
    expect(config_adopt_area(&cfg, "extra") == 2, "adopt twice is a no-op");
    expect(config_adopt_area(&cfg, "missing.tag") == 1, "missing base is not added");
    config_free(&cfg);
    text = read_all(conf, NULL);
    expect(text && strstr(text, "echodir lrs-selftest/echos\n\n[areas]\nechoarea ru.qico\n") != NULL,
        "areas stands in front of the echo list");
    expect(text && strstr(text, "echoarea extra\n") != NULL, "config gained echoarea extra");
    free(text);
    /* A hand edit may leave blank lines in the section. The next add
     * rewrites that block without them. */
    text = read_all(conf, NULL);
    if (text) {
        char *gap = strstr(text, "[areas]\n");
        FILE *edit;
        expect(gap != NULL, "areas keyword present");
        if (gap) {
            edit = fopen(conf, "wb");
            if (edit) {
                fwrite(text, 1, (size_t)(gap - text), edit);
                fputs("[areas]\n\n\n", edit);
                fputs(gap + strlen("[areas]\n"), edit);
                fclose(edit);
            }
        }
        free(text);
    }
    expect(config_load(conf, &cfg) == 0, "reload after a gapped edit");
    expect(config_adopt_area(&cfg, "more") == 0, "adopt more");
    config_free(&cfg);
    text = read_all(conf, NULL);
    expect(text && strstr(text, "[areas]\nechoarea ru.qico\nechoarea OTHER lrs-selftest/explicit\nechoarea extra\nechoarea more\n") != NULL,
        "section has no blank lines between areas");
    expect(text && strstr(text, "[areas]\n\n") == NULL, "no blank line after areas");
    free(text);
    /* Deleting the keyword must not split the list. The next add puts
     * "areas" back in front of the echoarea lines at the end. */
    text = read_all(conf, NULL);
    if (text) {
        char *kw = strstr(text, "[areas]\n");
        FILE *edit;
        expect(kw != NULL, "areas keyword before the recovery check");
        if (kw) {
            memmove(kw, kw + strlen("[areas]\n"), strlen(kw + strlen("[areas]\n")) + 1);
            edit = fopen(conf, "wb");
            if (edit) {
                fputs(text, edit);
                fclose(edit);
            }
        }
        free(text);
    }
    fp = fopen("lrs-selftest/echos/third.sqd", "wb");
    if (fp)
        fclose(fp);
    expect(config_load(conf, &cfg) == 0, "reload after areas was deleted");
    expect(config_adopt_area(&cfg, "third") == 0, "adopt third restores areas");
    config_free(&cfg);
    text = read_all(conf, NULL);
    expect(text && strstr(text, "[areas]\nechoarea ru.qico\nechoarea OTHER lrs-selftest/explicit\nechoarea extra\nechoarea more\nechoarea third\n") != NULL,
        "deleted areas keyword was restored");
    expect(text && strstr(text, "echodir lrs-selftest/echos\n\n[areas]\n") != NULL,
        "settings above areas were left in place");
    free(text);
    /* An echoarea whose base was deleted is taken out of the config.
     * The neighbouring lines stay, with no blank left behind. */
    fp = fopen(conf, "ab");
    if (fp) {
        fputs("echoarea ghost lrs-selftest/missing\n", fp);
        fclose(fp);
    }
    expect(config_load(conf, &cfg) == 0, "reload with a deleted base");
    expect(config_forget_area(&cfg, "ghost") == 0, "forget ghost");
    expect(config_has_area(&cfg, "ghost") == 0, "ghost left memory");
    config_free(&cfg);
    text = read_all(conf, NULL);
    expect(text && strstr(text, "echoarea ghost") == NULL, "ghost left the file");
    expect(text && strstr(text, "echoarea third\n") != NULL, "last real area stayed");
    free(text);
    {
        Sq sq;
        expect(sq_open(&sq, "lrs-selftest/missing", 0, 0) == 2, "missing base is not an error");
    }
}

/* A subdirectory of echodir is an echo only when it is a Msg area.
 * Anything else is a folder of Squish and JAM files: those files are
 * adopted with their path, and the folder name is not a tag. A *.sqd
 * sitting inside the Msg area is a file in that area, not another echo.
 * The same tag in two such folders is not a choice. */
static void test_nested_bases(void)
{
    Config cfg;
    char *text;
    FILE *fp;
    const char *conf = "lrs-selftest/nest.conf";
    unsigned char msg = 0;
    mkdir_one("lrs-selftest");
    mkdir_one("lrs-selftest/nest");
    mkdir_one("lrs-selftest/nest/group");
    mkdir_one("lrs-selftest/nest/other");
    mkdir_one("lrs-selftest/nest/ru.msg");
    /* The second half of this test leaves a duplicate here. A rerun
     * must start with one alpha. */
    remove("lrs-selftest/nest/other/alpha.sqd");
    /* A directory whose name looks like a base file, and a dotted
     * folder, must be ignored on Windows and on Unix alike. */
    mkdir_one("lrs-selftest/nest/notabase.sqd");
    mkdir_one("lrs-selftest/nest/.hidden");
    fp = fopen("lrs-selftest/nest/.echo.sqd", "wb");
    expect(fp != NULL, "create a dotted squish name");
    if (fp)
        fclose(fp);
    fp = fopen("lrs-selftest/nest/.hidden/secret.sqd", "wb");
    expect(fp != NULL, "create a squish file in a dotted folder");
    if (fp)
        fclose(fp);
    fp = fopen("lrs-selftest/nest/group/alpha.sqd", "wb");
    expect(fp != NULL, "create nested alpha.sqd");
    if (fp)
        fclose(fp);
    fp = fopen("lrs-selftest/nest/group/beta.jhr", "wb");
    expect(fp != NULL, "create nested beta.jhr");
    if (fp)
        fclose(fp);
    fp = fopen("lrs-selftest/nest/other/readme.txt", "wb");
    expect(fp != NULL, "create a non-base file in a folder");
    if (fp)
        fclose(fp);
    expect(write_bytes("lrs-selftest/nest/ru.msg/1.msg", &msg, 1) == 0, "create msg area file");
    fp = fopen("lrs-selftest/nest/ru.msg/gamma.sqd", "wb");
    expect(fp != NULL, "create sqd inside the msg area");
    if (fp)
        fclose(fp);
    fp = fopen(conf, "wb");
    expect(fp != NULL, "create nest.conf");
    if (!fp)
        return;
    fputs("address 2:203/910\n"
          "peer 2:203/910.1\n"
          "inbound lrs-selftest\n"
          "outbound lrs-selftest\n"
          "state lrs-selftest/nest.state\n"
          "echodir lrs-selftest/nest\n", fp);
    fclose(fp);
    expect(config_load(conf, &cfg) == 0, "load nest config");
    expect(config_discover(&cfg) == 0, "discover nested bases");
    expect(config_has_area(&cfg, "alpha") == 1, "nested squish is an area");
    expect(config_has_area(&cfg, "beta") == 1, "nested jam is an area");
    expect(config_has_area(&cfg, "ru.msg") == 1, "msg directory is an area");
    expect(config_has_area(&cfg, "group") == 0, "squish folder is not an area");
    expect(config_has_area(&cfg, "other") == 0, "plain folder is not an area");
    expect(config_has_area(&cfg, "gamma") == 0, "sqd inside a msg area is not an area");
    expect(config_has_area(&cfg, "notabase") == 0, "a directory named .sqd is not a base");
    expect(config_has_area(&cfg, ".echo") == 0, "a dotted file name is not a base");
    expect(config_has_area(&cfg, "secret") == 0, "a dotted folder is not scanned");
    expect(cfg.n == 3, "three nested areas");
    expect(strcmp(cfg.area[0].path, "lrs-selftest/nest/group/alpha") == 0
        || strcmp(cfg.area[1].path, "lrs-selftest/nest/group/alpha") == 0
        || strcmp(cfg.area[2].path, "lrs-selftest/nest/group/alpha") == 0,
        "nested squish keeps its directory");
    expect(strcmp(cfg.area[0].path, "lrs-selftest/nest/ru.msg") == 0
        || strcmp(cfg.area[1].path, "lrs-selftest/nest/ru.msg") == 0
        || strcmp(cfg.area[2].path, "lrs-selftest/nest/ru.msg") == 0,
        "msg area path is the directory");
    config_free(&cfg);
    text = read_all(conf, NULL);
    expect(text && strstr(text, "echoarea alpha lrs-selftest/nest/group/alpha\n") != NULL,
        "nested squish is written with its path");
    expect(text && strstr(text, "echoarea beta lrs-selftest/nest/group/beta\n") != NULL,
        "nested jam is written with its path");
    expect(text && strstr(text, "echoarea ru.msg\n") != NULL, "msg area keeps the short form");
    expect(!text || strstr(text, "echoarea group") == NULL, "folder name was not written");
    expect(!text || strstr(text, "echoarea gamma") == NULL, "inner sqd was not written");
    free(text);
    fp = fopen("lrs-selftest/nest/other/alpha.sqd", "wb");
    expect(fp != NULL, "create a second alpha.sqd");
    if (fp)
        fclose(fp);
    fp = fopen(conf, "wb");
    expect(fp != NULL, "rewrite nest.conf");
    if (!fp)
        return;
    fputs("address 2:203/910\n"
          "peer 2:203/910.1\n"
          "inbound lrs-selftest\n"
          "outbound lrs-selftest\n"
          "state lrs-selftest/nest.state\n"
          "echodir lrs-selftest/nest\n", fp);
    fclose(fp);
    expect(config_load(conf, &cfg) == 0, "reload nest config");
    expect(config_discover(&cfg) == 0, "discover with two alphas");
    expect(config_has_area(&cfg, "alpha") == 0, "two places for one tag are not added");
    expect(config_has_area(&cfg, "beta") == 1, "the unique nested base is still added");
    expect(config_has_area(&cfg, "ru.msg") == 1, "msg area is still added");
    config_free(&cfg);
}

/* A question in the newest snapshot forgets the client counter for
 * that echo and ignores an older, higher generation sitting beside it.
 * A real cursor in the newest snapshot does not: a stale question in
 * an older file must not make a generation we have already seen look
 * new. A "still subscribed" line is not a question either. */
static int write_snap(const char *path, const LrpFile *file)
{
    char *text = lrp_file_format(file);
    int rc;
    if (!text)
        return -1;
    rc = write_bytes(path, (const unsigned char *)text, strlen(text));
    free(text);
    return rc;
}

static int add_echo(LrpFile *file, const char *tag, uint32_t gen, uint32_t seen,
    int64_t updated, int request, const char *msgid)
{
    LrpArea a;
    memset(&a, 0, sizeof a);
    snprintf(a.tag, sizeof a.tag, "%s", tag);
    snprintf(a.msgid, sizeof a.msgid, "%s", msgid && msgid[0] ? msgid : "-");
    a.date = -1;
    a.gen = gen;
    a.seen = seen;
    a.updated = updated;
    a.request = request;
    return lrp_file_add(file, &a);
}

static uint32_t area_peergen(const char *state, const char *tag)
{
    State st;
    StArea *a;
    uint32_t gen = 0xffffffffu;
    memset(&st, 0, sizeof st);
    if (state_load(state, &st) != 0)
        return gen;
    a = state_area(&st, tag);
    if (a)
        gen = a->peergen;
    state_free(&st);
    return gen;
}

static uint32_t area_msgno(const char *base)
{
    Sq sq;
    uint32_t msgno = 0xffffffffu;
    if (sq_open(&sq, base, 0, 0) != 0)
        return msgno;
    if (sq_read_lastread(&sq, &msgno, NULL) != 0)
        msgno = 0xffffffffu;
    sq_close(&sq);
    return msgno;
}

/* 0 when the echo is in the state file. Does not create a record. */
static int area_reply_gen(const char *state, const char *tag, int *reply, uint32_t *gen)
{
    State st;
    size_t i;
    int found = 0;
    memset(&st, 0, sizeof st);
    if (state_load(state, &st) != 0)
        return -1;
    for (i = 0; i < st.n; i++) {
        if (str_icmp(st.area[i].tag, tag) != 0)
            continue;
        if (reply)
            *reply = st.area[i].reply;
        if (gen)
            *gen = st.area[i].gen;
        found = 1;
        break;
    }
    state_free(&st);
    return found ? 0 : -1;
}

/* A question is not a cursor. When the node's lastread cannot be named
 * yet, the question is kept and answered by the later sync that can
 * name it. When the lastread is already a message, the same sync
 * answers and does not move GoldED. */
static void test_ask_waits(void)
{
    Config cfg;
    LrpFile file;
    Sq sq;
    const char *conf = "lrs-selftest/askwait/node.conf";
    const char *state = "lrs-selftest/askwait/node.state";
    const char *base = "lrs-selftest/askwait/one/echo";
    const char *msg1 = "<1187509996@ddt.demos.su> 93d75b8f";
    char path[LRP_PATH];
    char *text;
    int reply = 0;
    uint32_t gen = 99;
    mkdir_one("lrs-selftest");
    mkdir_one("lrs-selftest/askwait");
    mkdir_one("lrs-selftest/askwait/in");
    mkdir_one("lrs-selftest/askwait/out");
    mkdir_one("lrs-selftest/askwait/one");
    remove(state);
    remove("lrs-selftest/askwait/in/c0000001.lrs");
    remove("lrs-selftest/askwait/out/s0000001.lrs");
    remove("lrs-selftest/askwait/out/00cb038e.flo");
    expect(build_base("lrs-selftest/askwait/one") == 0, "askwait base");
    /* Slot 5 is what build_base writes, and it is not a message. */
    expect(sq_open(&sq, base, 0, 0) == 0 && sq_read_lastread(&sq, &gen, NULL) == 0 && gen == 5,
        "unreadable lastread starts at 5");
    sq_close(&sq);
    gen = 99;
    expect(write_bytes(conf, (const unsigned char *)
        "address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/askwait/in\n"
        "outbound lrs-selftest/askwait/out\n"
        "state lrs-selftest/askwait/node.state\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/askwait/one/echo\n",
        strlen("address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/askwait/in\n"
        "outbound lrs-selftest/askwait/out\n"
        "state lrs-selftest/askwait/node.state\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/askwait/one/echo\n")) == 0, "askwait config");
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 0, 0, -1, 1, "-") == 0, "askwait question");
    expect(write_snap("lrs-selftest/askwait/in/c0000001.lrs", &file) == 0, "askwait snap");
    lrp_file_free(&file);
    expect(config_load(conf, &cfg) == 0, "load askwait");
    expect(cmd_sync(&cfg) == 0, "sync askwait");
    config_free(&cfg);
    expect(area_msgno(base) == 5, "question does not move lastread");
    expect(area_reply_gen(state, "ONE", &reply, &gen) == 0 && reply == 1 && gen == 0,
        "question is remembered without a generation");
    expect(path_join(path, sizeof path, "lrs-selftest/askwait/out", "s0000001.lrs") == 0
        && !path_exists(path), "no answer while the cursor has no MSGID");

    expect(sq_open(&sq, base, 0, 0) == 0 && sq_write_lastread(&sq, 1) == 0, "seat a real message");
    sq_close(&sq);
    expect(config_load(conf, &cfg) == 0, "reload askwait");
    expect(cmd_sync(&cfg) == 0, "sync the deferred answer");
    config_free(&cfg);
    expect(area_msgno(base) == 1, "deferred answer still does not move lastread");
    expect(area_reply_gen(state, "ONE", &reply, &gen) == 0 && reply == 0 && gen == 1,
        "deferred answer clears the question");
    text = read_all(path, NULL);
    expect(text && strstr(text, msg1) != NULL, "deferred answer names message 1");
    free(text);

    /* A question that arrives when the cursor can already be named is
     * answered in that same run, and GoldED's lastread stays. */
    remove("lrs-selftest/asknow/node.state");
    remove("lrs-selftest/asknow/in/c0000001.lrs");
    remove("lrs-selftest/asknow/out/s0000001.lrs");
    remove("lrs-selftest/asknow/out/00cb038e.flo");
    mkdir_one("lrs-selftest/asknow");
    mkdir_one("lrs-selftest/asknow/in");
    mkdir_one("lrs-selftest/asknow/out");
    mkdir_one("lrs-selftest/asknow/one");
    expect(build_base("lrs-selftest/asknow/one") == 0, "asknow base");
    expect(sq_open(&sq, "lrs-selftest/asknow/one/echo", 0, 0) == 0
        && sq_write_lastread(&sq, 1) == 0, "asknow lastread");
    sq_close(&sq);
    expect(write_bytes("lrs-selftest/asknow/node.conf", (const unsigned char *)
        "address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/asknow/in\n"
        "outbound lrs-selftest/asknow/out\n"
        "state lrs-selftest/asknow/node.state\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/asknow/one/echo\n",
        strlen("address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/asknow/in\n"
        "outbound lrs-selftest/asknow/out\n"
        "state lrs-selftest/asknow/node.state\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/asknow/one/echo\n")) == 0, "asknow config");
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 0, 0, -1, 1, "-") == 0, "asknow question");
    expect(write_snap("lrs-selftest/asknow/in/c0000001.lrs", &file) == 0, "asknow snap");
    lrp_file_free(&file);
    expect(config_load("lrs-selftest/asknow/node.conf", &cfg) == 0, "load asknow");
    expect(cmd_sync(&cfg) == 0, "sync asknow");
    config_free(&cfg);
    expect(area_msgno("lrs-selftest/asknow/one/echo") == 1, "ready question leaves lastread");
    expect(path_join(path, sizeof path, "lrs-selftest/asknow/out", "s0000001.lrs") == 0, "asknow path");
    text = read_all(path, NULL);
    expect(text && strstr(text, msg1) != NULL, "ready question is answered at once");
    free(text);
}

static void test_reask(void)
{
    Config cfg;
    LrpFile file;
    Sq sq;
    const char *conf = "lrs-selftest/reask/node.conf";
    const char *state = "lrs-selftest/reask/node.state";
    const char *one = "lrs-selftest/reask/one/echo";
    const char *two = "lrs-selftest/reask/two/echo";
    const char *msg1 = "<1187509996@ddt.demos.su> 93d75b8f";
    const char *msg2 = "FIRST 00000001";
    char path[LRP_PATH];
    char *text;
    mkdir_one("lrs-selftest");
    mkdir_one("lrs-selftest/reask");
    mkdir_one("lrs-selftest/reask/in");
    mkdir_one("lrs-selftest/reask/out");
    mkdir_one("lrs-selftest/reask/one");
    mkdir_one("lrs-selftest/reask/two");
    mkdir_one("lrs-selftest/reask/echos");
    /* A previous run leaves state and a queued snapshot behind. Those
     * would make this pass treat a fresh client generation as a replay. */
    remove("lrs-selftest/reask/node.state");
    remove("lrs-selftest/reask/in/c0000001.lrs");
    remove("lrs-selftest/reask/in/c0000003.lrs");
    remove("lrs-selftest/reask/in/c0000004.lrs");
    remove("lrs-selftest/reask/in/c0000005.lrs");
    remove("lrs-selftest/reask/in/c0000006.lrs");
    remove("lrs-selftest/reask/in/c0000007.lrs");
    remove("lrs-selftest/reask/in/c0000008.lrs");
    remove("lrs-selftest/reask/out/s0000001.lrs");
    remove("lrs-selftest/reask/out/s0000002.lrs");
    remove("lrs-selftest/reask/out/00cb038e.pnt/00000001.flo");
    expect(build_base("lrs-selftest/reask/one") == 0, "reask base one");
    expect(build_base("lrs-selftest/reask/two") == 0, "reask base two");
    expect(sq_open(&sq, one, 0, 0) == 0 && sq_write_lastread(&sq, 2) == 0, "seat one on msg 2");
    sq_close(&sq);
    expect(sq_open(&sq, two, 0, 0) == 0 && sq_write_lastread(&sq, 2) == 0, "seat two on msg 2");
    sq_close(&sq);
    expect(write_bytes(conf, (const unsigned char *)
        "address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/reask/in\n"
        "outbound lrs-selftest/reask/out\n"
        "state lrs-selftest/reask/node.state\n"
        "echodir lrs-selftest/reask/echos\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/reask/one/echo\n"
        "echoarea TWO lrs-selftest/reask/two/echo\n",
        strlen("address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/reask/in\n"
        "outbound lrs-selftest/reask/out\n"
        "state lrs-selftest/reask/node.state\n"
        "echodir lrs-selftest/reask/echos\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/reask/one/echo\n"
        "echoarea TWO lrs-selftest/reask/two/echo\n")) == 0, "reask config");

    /* Both echoes already exchanged. The node has seen client gen 4. */
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 4, 1, 100, 0, msg1) == 0, "seed one");
    expect(add_echo(&file, "TWO", 4, 1, 100, 0, msg1) == 0, "seed two");
    expect(write_snap("lrs-selftest/reask/in/c0000001.lrs", &file) == 0, "write seed");
    lrp_file_free(&file);
    expect(config_load(conf, &cfg) == 0, "load seed config");
    expect(cmd_sync(&cfg) == 0, "sync seed");
    config_free(&cfg);
    expect(area_peergen(state, "ONE") == 4 && area_peergen(state, "TWO") == 4, "seed peergen 4");
    expect(area_msgno(one) == 1 && area_msgno(two) == 1, "seed landed on msg 1");

    /* Newest file asks again for ONE and continues TWO. An older file
     * still offers ONE a higher generation, which must not win. */
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 9, 1, 300, 0, msg2) == 0, "stale one");
    expect(add_echo(&file, "TWO", 4, 1, 100, 0, msg1) == 0, "stale two");
    expect(write_snap("lrs-selftest/reask/in/c0000003.lrs", &file) == 0, "write stale");
    lrp_file_free(&file);
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 0, 0, -1, 1, "-") == 0, "reask one");
    expect(add_echo(&file, "TWO", 5, 1, 200, 0, msg2) == 0, "continue two");
    expect(write_snap("lrs-selftest/reask/in/c0000004.lrs", &file) == 0, "write reask");
    lrp_file_free(&file);
    expect(config_load(conf, &cfg) == 0, "load reask config");
    expect(cmd_sync(&cfg) == 0, "sync reask");
    config_free(&cfg);
    expect(area_peergen(state, "ONE") == 0, "question clears ONE");
    expect(area_msgno(one) == 1, "question leaves ONE lastread");
    expect(area_peergen(state, "TWO") == 5, "TWO keeps its counter");
    expect(area_msgno(two) == 2, "TWO follows its new cursor");
    expect(path_join(path, sizeof path, "lrs-selftest/reask/out", "s0000001.lrs") == 0, "reply path");
    text = read_all(path, NULL);
    expect(text && strstr(text, "\"tag\":\"ONE\"") != NULL, "reply names ONE");
    expect(text && strstr(text, msg1) != NULL, "reply carries ONE's current msgid");
    free(text);

    /* The client's first reading after the question is generation 1.
     * TWO repeats a generation the node has already applied. */
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 1, 1, 400, 0, msg2) == 0, "fresh gen 1");
    expect(add_echo(&file, "TWO", 5, 1, 200, 0, msg2) == 0, "TWO replay");
    expect(write_snap("lrs-selftest/reask/in/c0000005.lrs", &file) == 0, "write gen 1");
    lrp_file_free(&file);
    expect(config_load(conf, &cfg) == 0, "load gen 1 config");
    expect(cmd_sync(&cfg) == 0, "sync gen 1");
    config_free(&cfg);
    expect(area_peergen(state, "ONE") == 1, "gen 1 is new after the question");
    expect(area_msgno(one) == 2, "gen 1 moves ONE");
    expect(area_peergen(state, "TWO") == 5 && area_msgno(two) == 2, "replay of TWO changes nothing");

    /* A generation we have already seen stays ignored when an older
     * file in the same inbound is a question. The newest record is a
     * cursor, so the question does not clear the counter. */
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 0, 0, -1, 1, "-") == 0, "old question");
    expect(add_echo(&file, "TWO", 5, 1, 200, 0, msg2) == 0, "old two");
    expect(write_snap("lrs-selftest/reask/in/c0000006.lrs", &file) == 0, "write old question");
    lrp_file_free(&file);
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 1, 1, 500, 0, msg1) == 0, "already seen gen");
    expect(add_echo(&file, "TWO", 5, 1, 200, 0, msg2) == 0, "two stays");
    expect(write_snap("lrs-selftest/reask/in/c0000007.lrs", &file) == 0, "write seen gen");
    lrp_file_free(&file);
    expect(config_load(conf, &cfg) == 0, "load seen-gen config");
    expect(cmd_sync(&cfg) == 0, "sync seen gen");
    config_free(&cfg);
    expect(area_peergen(state, "ONE") == 1, "old question does not clear");
    expect(area_msgno(one) == 2, "already seen gen does not move ONE");

    /* The line that only keeps the subscription is not a question. */
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    expect(add_echo(&file, "ONE", 0, 0, -1, 0, "-") == 0, "still subscribed");
    expect(add_echo(&file, "TWO", 5, 1, 200, 0, msg2) == 0, "two listed");
    expect(write_snap("lrs-selftest/reask/in/c0000008.lrs", &file) == 0, "write listed");
    lrp_file_free(&file);
    expect(config_load(conf, &cfg) == 0, "load listed config");
    expect(cmd_sync(&cfg) == 0, "sync listed");
    config_free(&cfg);
    expect(area_peergen(state, "ONE") == 1 && area_msgno(one) == 2, "subscription line keeps ONE");
    expect(area_peergen(state, "TWO") == 5, "subscription line keeps TWO");
}

/* Opus/HPT date word: 1999-06-15. Time word: 12:00:00. */
#define MSG_STAMP_DATE 9935
#define MSG_STAMP_TIME 24576

static int write_stored(const char *path, const char *date, unsigned dostime_d,
    unsigned dostime_t, const char *body)
{
    unsigned char hdr[MSG_HDR_BYTES];
    FILE *fp;
    size_t n;
    memset(hdr, 0, sizeof hdr);
    if (date) {
        n = strlen(date);
        if (n > 19)
            n = 19;
        memcpy(hdr + 144, date, n);
    }
    put_u16(hdr + 176, dostime_d);
    put_u16(hdr + 178, dostime_t);
    fp = fopen(path, "wb");
    if (!fp)
        return -1;
    if (fwrite(hdr, 1, sizeof hdr, fp) != sizeof hdr) {
        fclose(fp);
        return -1;
    }
    n = strlen(body) + 1;
    if (fwrite(body, 1, n, fp) != n) {
        fclose(fp);
        return -1;
    }
    return fclose(fp);
}

static void test_msg(void)
{
    char dir[LRP_PATH];
    char path[LRP_PATH];
    char base[LRP_PATH];
    Msg msg;
    Base b;
    char msgid[LRP_MSGID];
    int64_t date = -1;
    int64_t ascii;
    int64_t stamp;
    uint32_t msgno = 99;
    SqHit hit;
    unsigned char lr[2];
    snprintf(dir, sizeof dir, "lrs-selftest/msgarea");
    mkdir_one("lrs-selftest");
    mkdir_one(dir);
    expect(path_join(path, sizeof path, dir, "1.msg") == 0, "msg 1 path");
    /* A valid Opus stamp sits in the zone/point bytes as well. The ASCII
     * field is the FTS-0001 date and must win. */
    expect(write_stored(path, "01 Jan 86  02:34:56", MSG_STAMP_DATE, MSG_STAMP_TIME,
        "\001MSGID: <one@example> abc\rHello") == 0, "write 1.msg");
    expect(path_join(path, sizeof path, dir, "2.msg") == 0, "msg 2 path");
    expect(write_stored(path, NULL, MSG_STAMP_DATE, MSG_STAMP_TIME,
        "\001MSGID: second 00000002\r") == 0, "write 2.msg");
    lr[0] = 1;
    lr[1] = 0;
    expect(path_join(path, sizeof path, dir, "lastread") == 0, "lastread path");
    expect(write_bytes(path, lr, 2) == 0, "write lastread");
    expect(msg_area(dir) == 1, "directory is a msg area");
    expect(msg_open(&msg, dir, 0, 0) == 0, "open msg");
    expect(msg_read_lastread(&msg, &msgno, NULL) == 0 && msgno == 1, "slot 0 is 1");
    ascii = parse_ftsc("01 Jan 86  02:34:56");
    stamp = ymd_hms_unix(1999, 6, 15, 12, 0, 0);
    expect(ascii > 0 && stamp > 0 && ascii != stamp, "the two dates differ");
    expect(msg_msgid_of(&msg, 1, msgid, sizeof msgid, &date) == 0, "msgid of 1");
    expect(strcmp(msgid, "<one@example> abc") == 0, "msg msgid");
    expect(date == ascii, "ASCII date wins over the Opus stamp");
    expect(msg_msgid_of(&msg, 2, msgid, sizeof msgid, &date) == 0, "msgid of 2");
    expect(strcmp(msgid, "second 00000002") == 0, "second msgid");
    expect(date == stamp, "empty ASCII field uses the Opus stamp");
    memset(&hit, 0, sizeof hit);
    expect(msg_find_msgid(&msg, "<one@example> abc", ascii, &hit) == 0, "find msg");
    expect(hit.found && hit.msgno == 1 && hit.date == ascii, "found 1.msg");
    expect(msg_write_lastread(&msg, 2) == 0, "write slot 0");
    msg_close(&msg);
    expect(msg_open(&msg, dir, 1, 0) == 0, "user 1");
    expect(msg_read_lastread(&msg, &msgno, NULL) == 0 && msgno == 0, "slot 1 was empty");
    expect(msg_write_lastread(&msg, 2) == 0, "write slot 1");
    msg_close(&msg);
    expect(msg_open(&msg, dir, 0, 0) == 0, "user 0 again");
    expect(msg_read_lastread(&msg, &msgno, NULL) == 0 && msgno == 2, "slot 0 stayed 2");
    msg_close(&msg);
    expect(msg_open(&msg, dir, 0, 0) == 0, "reopen for the wide write");
    expect(msg_write_lastread(&msg, 70000) != 0, "65536 does not fit");
    msg_close(&msg);
    expect(msg_open(&msg, dir, 0, 0) == 0, "cursor unchanged");
    expect(msg_read_lastread(&msg, &msgno, NULL) == 0 && msgno == 2, "wide write did not land");
    msg_close(&msg);
    expect(base_open(&b, dir, 0, "", 0, 0) == 0 && b.kind == BASE_MSG, "dispatch msg");
    base_close(&b);

    /* Squish files beside the same directory are a second cursor. */
    snprintf(dir, sizeof dir, "lrs-selftest/msgmix/echo");
    mkdir_one("lrs-selftest/msgmix");
    mkdir_one(dir);
    expect(path_join(path, sizeof path, dir, "1.msg") == 0, "mix msg");
    expect(write_stored(path, "01 Jan 86  02:34:56", 0, 0, "\001MSGID: mix 1\r") == 0,
        "write mix msg");
    expect(path_join(base, sizeof base, "lrs-selftest/msgmix", "echo") == 0, "mix stem");
    expect(path_join(path, sizeof path, "lrs-selftest/msgmix", "echo.sqd") == 0, "mix sqd");
    expect(write_bytes(path, (const unsigned char *)"x", 1) == 0, "write mix sqd");
    expect(path_join(path, sizeof path, "lrs-selftest/msgmix", "echo.sqi") == 0, "mix sqi");
    expect(write_bytes(path, (const unsigned char *)"x", 1) == 0, "write mix sqi");
    expect(base_open(&b, base, 0, "", 0, 0) == -1, "msg and squish are refused");
}

/* GoldED's scan list is text. A CR from a Windows editor is not
 * part of the echotag. */
static void cr_strip(char *s)
{
    char *w;
    const char *r;
    if (!s)
        return;
    w = s;
    for (r = s; *r; r++) {
        if (*r != '\r')
            *w++ = *r;
    }
    *w = '\0';
}

/* How many lines are exactly this tag. GoldED also accepts several
 * tags on one line; this count is for the one-tag lines lrs writes. */
static int tag_lines(const char *text, const char *tag)
{
    int n = 0;
    const char *p;
    size_t len;
    if (!text || !tag)
        return 0;
    len = strlen(tag);
    for (p = text; *p; p++) {
        int at_line = p == text || p[-1] == '\n';
        if (at_line && strncmp(p, tag, len) == 0 && (p[len] == '\0' || p[len] == '\n'))
            n++;
    }
    return n;
}

static int scan_sync(const char *conf, const char *snap, uint32_t gen,
    int64_t updated, const char *msgid)
{
    LrpFile file;
    Config cfg;
    int rc;
    memset(&file, 0, sizeof file);
    snprintf(file.from, sizeof file.from, "%s", "2:203/910.1");
    /* seen 1: after a server baseline the node already has a generation,
     * and seen 0 would keep the node's own cursor. */
    if (add_echo(&file, "ONE", gen, 1, updated, 0, msgid) != 0) {
        lrp_file_free(&file);
        return -1;
    }
    if (write_snap(snap, &file) != 0) {
        lrp_file_free(&file);
        return -1;
    }
    lrp_file_free(&file);
    if (config_load(conf, &cfg) != 0)
        return -1;
    rc = cmd_sync(&cfg);
    config_free(&cfg);
    return rc;
}

/* scanthis is off unless the config names a file. A changed lastread
 * appends that tag beside whatever hpt already wrote, once, and a busy
 * list does not fail the sync or change the bytes already there. */
static void test_scanthis(void)
{
    const char *msg1 = "<1187509996@ddt.demos.su> 93d75b8f";
    const char *msg2 = "FIRST 00000001";
    const char *off_conf = "lrs-selftest/scanoff/node.conf";
    const char *conf = "lrs-selftest/scan/node.conf";
    const char *base = "lrs-selftest/scan/base/echo";
    const char *list = "lrs-selftest/scan/scan.flg";
    const char *plain =
        "address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/scan/in\n"
        "outbound lrs-selftest/scan/out\n"
        "state lrs-selftest/scan/node.state\n"
        "echodir lrs-selftest/scan/echos\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/scan/base/echo\n";
    const char *with =
        "address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/scan/in\n"
        "outbound lrs-selftest/scan/out\n"
        "state lrs-selftest/scan/node.state\n"
        "echodir lrs-selftest/scan/echos\n"
        "scanthis lrs-selftest/scan/scan.flg\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/scan/base/echo\n";
    const char *off =
        "address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/scanoff/in\n"
        "outbound lrs-selftest/scanoff/out\n"
        "state lrs-selftest/scanoff/node.state\n"
        "echodir lrs-selftest/scanoff/echos\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/scanoff/base/echo\n";
    const char *empty_key =
        "address 2:203/910\n"
        "peer 2:203/910.1\n"
        "server yes\n"
        "inbound lrs-selftest/scan/in\n"
        "outbound lrs-selftest/scan/out\n"
        "state lrs-selftest/scan/node.state\n"
        "echodir lrs-selftest/scan/echos\n"
        "scanthis \"\"\n"
        "[areas]\n"
        "echoarea ONE lrs-selftest/scan/base/echo\n";
    Config cfg;
    char *text;
    mkdir_one("lrs-selftest");
    mkdir_one("lrs-selftest/scanoff");
    mkdir_one("lrs-selftest/scanoff/in");
    mkdir_one("lrs-selftest/scanoff/out");
    mkdir_one("lrs-selftest/scanoff/echos");
    mkdir_one("lrs-selftest/scanoff/base");
    mkdir_one("lrs-selftest/scan");
    mkdir_one("lrs-selftest/scan/in");
    mkdir_one("lrs-selftest/scan/out");
    mkdir_one("lrs-selftest/scan/echos");
    mkdir_one("lrs-selftest/scan/base");
    remove("lrs-selftest/scanoff/node.state");
    remove("lrs-selftest/scanoff/scan.flg");
    remove("lrs-selftest/scan/node.state");
    remove(list);
    remove("lrs-selftest/scan/busy.log");

    expect(write_bytes("lrs-selftest/scan/empty.conf",
            (const unsigned char *)empty_key, strlen(empty_key)) == 0, "empty scanthis conf");
    expect(config_load("lrs-selftest/scan/empty.conf", &cfg) == 0, "load empty scanthis");
    expect(cfg.scanthis[0] == '\0', "empty scanthis is off");
    config_free(&cfg);

    expect(write_bytes(off_conf, (const unsigned char *)off, strlen(off)) == 0, "scanoff conf");
    expect(build_base("lrs-selftest/scanoff/base") == 0, "scanoff base");
    expect(config_load(off_conf, &cfg) == 0 && cfg.scanthis[0] == '\0', "scanthis defaults off");
    config_free(&cfg);
    expect(scan_sync(off_conf, "lrs-selftest/scanoff/in/c0000001.lrs", 1, 100, msg1) == 0,
        "sync without scanthis");
    expect(area_msgno("lrs-selftest/scanoff/base/echo") == 1, "cursor moves without scanthis");
    expect(!path_exists("lrs-selftest/scanoff/scan.flg"), "absent key creates no list");

    expect(write_bytes(conf, (const unsigned char *)plain, strlen(plain)) == 0, "plain scan conf");
    expect(config_load(conf, &cfg) == 0 && cfg.scanthis[0] == '\0', "plain conf has no scanthis");
    config_free(&cfg);
    expect(write_bytes(conf, (const unsigned char *)with, strlen(with)) == 0, "scanthis conf");
    expect(config_load(conf, &cfg) == 0
        && strcmp(cfg.scanthis, list) == 0, "scanthis path is kept");
    config_free(&cfg);

    expect(build_base("lrs-selftest/scan/base") == 0, "scan base");
    /* hpt's line, without the newline a finished line would have.
     * The tag we add has to stay on its own line. */
    expect(write_bytes(list, (const unsigned char *)"kept", 4) == 0, "seed list without newline");
    expect(scan_sync(conf, "lrs-selftest/scan/in/c0000001.lrs", 1, 100, msg1) == 0,
        "sync appends scanthis");
    expect(area_msgno(base) == 1, "scanthis sync moved the cursor");
    text = read_all(list, NULL);
    cr_strip(text);
    expect(text && strcmp(text, "kept\nONE\n") == 0, "tag appended on its own line");
    free(text);

    expect(scan_sync(conf, "lrs-selftest/scan/in/c0000002.lrs", 2, 200, msg1) == 0,
        "sync same cursor");
    text = read_all(list, NULL);
    cr_strip(text);
    expect(text && tag_lines(text, "ONE") == 1, "same lastread is not listed again");
    free(text);

    expect(write_bytes(list, (const unsigned char *)"one\n", 4) == 0, "lowercase existing tag");
    expect(scan_sync(conf, "lrs-selftest/scan/in/c0000003.lrs", 3, 300, msg2) == 0,
        "sync while tag is already listed");
    expect(area_msgno(base) == 2, "cursor moves when the tag is already listed");
    text = read_all(list, NULL);
    cr_strip(text);
    expect(text && strcmp(text, "one\n") == 0, "existing tag is not duplicated");
    free(text);

    expect(remove(list) == 0, "remove list before create");
    expect(scan_sync(conf, "lrs-selftest/scan/in/c0000004.lrs", 4, 400, msg1) == 0,
        "sync creates the list");
    text = read_all(list, NULL);
    cr_strip(text);
    expect(text && strcmp(text, "ONE\n") == 0, "missing list is created");
    free(text);

#ifdef _WIN32
    {
        HANDLE lock = CreateFileA(list, GENERIC_READ, 0, NULL, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, NULL);
        expect(lock != INVALID_HANDLE_VALUE, "lock scanthis without sharing");
        if (lock != INVALID_HANDLE_VALUE) {
            log_open("lrs-selftest/scan/busy.log");
            expect(scan_sync(conf, "lrs-selftest/scan/in/c0000005.lrs", 5, 500, msg2) == 0,
                "busy scanthis still syncs");
            log_close();
            CloseHandle(lock);
            expect(area_msgno(base) == 2, "cursor is written while scanthis is busy");
            text = read_all(list, NULL);
            cr_strip(text);
            expect(text && strcmp(text, "ONE\n") == 0, "busy scanthis is left unchanged");
            free(text);
            text = read_all("lrs-selftest/scan/busy.log", NULL);
            expect(text && strstr(text, "is busy") != NULL, "busy scanthis is logged");
            free(text);
        }
    }
#endif

    mkdir_one("lrs-selftest/scan/dirflag");
    {
        const char *as_dir =
            "address 2:203/910\n"
            "peer 2:203/910.1\n"
            "server yes\n"
            "inbound lrs-selftest/scan/in\n"
            "outbound lrs-selftest/scan/out\n"
            "state lrs-selftest/scan/node.state\n"
            "echodir lrs-selftest/scan/echos\n"
            "scanthis lrs-selftest/scan/dirflag\n"
            "[areas]\n"
            "echoarea ONE lrs-selftest/scan/base/echo\n";
        expect(write_bytes(conf, (const unsigned char *)as_dir, strlen(as_dir)) == 0,
            "directory scanthis conf");
    }
    expect(scan_sync(conf, "lrs-selftest/scan/in/c0000006.lrs", 6, 600, msg1) == 0,
        "directory scanthis still syncs");
    expect(area_msgno(base) == 1, "cursor moves when scanthis is a directory");
    expect(path_is_dir("lrs-selftest/scan/dirflag") == 1, "directory scanthis stays a directory");
}

int selftest(void)
{
    g_fail = 0;
    test_decide();
    test_bso();
    test_lrp_text();
    test_state();
    test_squish();
    test_squish_sql_states();
    test_jam();
    test_jam_jlr_states();
    test_msg();
    test_log();
    test_areas();
    test_nested_bases();
    test_ask_waits();
    test_reask();
    test_scanthis();
    if (g_fail) {
        fprintf(stderr, "selftest: %d failure%s\n", g_fail, g_fail == 1 ? "" : "s");
        return 1;
    }
    printf("selftest: ok\n");
    return 0;
}
