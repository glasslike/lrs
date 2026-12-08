#include "base.h"

#include <string.h>

static int ext_exists(const char *stem, const char *ext)
{
    char path[LRP_PATH];
    if (!stem || !stem[0])
        return 0;
    if (snprintf(path, sizeof path, "%s%s", stem, ext) >= (int)sizeof path)
        return 0;
    return path_exists(path);
}

/* The presence check and the later open are separate steps. Each one
 * records both pairs, so a JAM base is not reported as a missing
 * Squish base. .sql and .jlr are not part of either pair; their reads
 * are logged when lastread is loaded. */
static void log_base_probe(const char *stem, int sqd, int sqi, int jhr, int jdx)
{
    const char *s = stem ? stem : "";
    log_debug(1, "%s.sqd: %s, %s.sqi: %s, %s.jhr: %s, %s.jdx: %s",
        s, sqd ? "found" : "no file",
        s, sqi ? "found" : "no file",
        s, jhr ? "found" : "no file",
        s, jdx ? "found" : "no file");
}

int base_present(const char *stem)
{
    char dir[LRP_PATH];
    const char *s;
    const char *slash = NULL;
    size_t n;
    int squish;
    int jam;
    if (!stem || !stem[0])
        return -1;
    {
        int sqd = ext_exists(stem, ".sqd");
        int sqi = ext_exists(stem, ".sqi");
        int jhr = ext_exists(stem, ".jhr");
        int jdx = ext_exists(stem, ".jdx");
        squish = sqd && sqi;
        jam = jhr && jdx;
        log_base_probe(stem, sqd, sqi, jhr, jdx);
    }
    if (squish || jam)
        return 1;
    for (s = stem; *s; s++) {
        if (*s == '/' || *s == '\\')
            slash = s;
    }
    if (!slash)
        return 0;
    n = (size_t)(slash - stem);
    if (n == 0 || n >= sizeof dir)
        return -1;
    memcpy(dir, stem, n);
    dir[n] = '\0';
    /* The files are absent, but so is the folder. The caller keeps the
     * area: the path may be a drive that is not mounted. */
    if (!path_exists(dir)) {
        log_debug(1, "%s: directory missing", dir);
        return -1;
    }
    return 0;
}

int base_open(Base *b, const char *stem, int squishuser, const char *jamuser,
    int exclusive)
{
    int squish;
    int jam;
    memset(b, 0, sizeof *b);
    {
        int sqd = ext_exists(stem, ".sqd");
        int sqi = ext_exists(stem, ".sqi");
        int jhr = ext_exists(stem, ".jhr");
        int jdx = ext_exists(stem, ".jdx");
        squish = sqd && sqi;
        jam = jhr && jdx;
        log_base_probe(stem, sqd, sqi, jhr, jdx);
    }
    if (squish && jam) {
        log_msg("%s: both Squish and JAM bases, not used", stem ? stem : "");
        return -1;
    }
    if (jam) {
        int rc = jam_open(&b->jam, stem, jamuser, exclusive);
        if (rc == 0)
            b->kind = BASE_JAM;
        return rc;
    }
    if (squish) {
        int rc = sq_open(&b->sq, stem, squishuser, exclusive);
        if (rc == 0)
            b->kind = BASE_SQUISH;
        return rc;
    }
    return 2;
}

void base_close(Base *b)
{
    if (!b)
        return;
    if (b->kind == BASE_JAM)
        jam_close(&b->jam);
    else if (b->kind == BASE_SQUISH)
        sq_close(&b->sq);
    b->kind = 0;
}

int base_read_lastread(Base *b, uint32_t *msgno, int64_t *mtime)
{
    if (b->kind == BASE_JAM)
        return jam_read_lastread(&b->jam, msgno, mtime);
    return sq_read_lastread(&b->sq, msgno, mtime);
}

int base_write_lastread(Base *b, uint32_t msgno)
{
    if (b->kind == BASE_JAM)
        return jam_write_lastread(&b->jam, msgno);
    return sq_write_lastread(&b->sq, msgno);
}

int base_lastread_zero_reason(Base *b, char *out, size_t cap)
{
    if (b->kind == BASE_JAM)
        return jam_lastread_zero_reason(&b->jam, out, cap);
    if (b->kind == BASE_SQUISH)
        return sq_lastread_zero_reason(&b->sq, out, cap);
    return -1;
}

int base_msgid_of(Base *b, uint32_t msgno, char *msgid_out, size_t cap, int64_t *date)
{
    if (b->kind == BASE_JAM)
        return jam_msgid_of(&b->jam, msgno, msgid_out, cap, date);
    return sq_msgid_of(&b->sq, msgno, msgid_out, cap, date);
}

int base_find_msgid(Base *b, const char *msgid, int64_t target_date, SqHit *hit)
{
    if (b->kind == BASE_JAM)
        return jam_find_msgid(&b->jam, msgid, target_date, hit);
    return sq_find_msgid(&b->sq, msgid, target_date, hit);
}
