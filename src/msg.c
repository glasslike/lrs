#include "msg.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

/* GoldED gefn.h compiles FIDOLASTREAD as this name. A copy that arrived
 * as LASTREAD is the same file on Windows and is recognised by a
 * case-insensitive look on any other disk. */
#define MSG_LASTREAD "lastread"

/* Kludges sit at the front of the text. 32KiB covers a long seen-by
 * and tear line without reading a whole message into memory. */
#define MSG_TEXT_CAP 32768

static void wr_u16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
}

/* GoldED builds the file as "%u.msg". A leading zero would be a
 * different name from the one the stored lastread opens, so only the
 * canonical decimal counts. 65536.msg does not fit the lastread word. */
static int msg_number(const char *name, uint32_t *num)
{
    size_t n;
    size_t i;
    unsigned long v;
    char *end;
    if (!name)
        return 0;
    n = strlen(name);
    if (n < 5 || str_icmp(name + n - 4, ".msg") != 0)
        return 0;
    n -= 4;
    if (n == 0 || n > 5 || name[0] == '0')
        return 0;
    for (i = 0; i < n; i++) {
        if (!isdigit((unsigned char)name[i]))
            return 0;
    }
    v = strtoul(name, &end, 10);
    if (end != name + n || v < 1 || v > 65535)
        return 0;
    if (num)
        *num = (uint32_t)v;
    return 1;
}

static int is_lastread_name(const char *name)
{
    return name && str_icmp(name, MSG_LASTREAD) == 0;
}

int msg_area(const char *dir)
{
    StrList names;
    size_t i;
    int found = 0;
    if (!dir || !dir[0] || !path_is_dir(dir))
        return 0;
    memset(&names, 0, sizeof names);
    if (dir_list(dir, &names) != 0) {
        strlist_free(&names);
        return -1;
    }
    for (i = 0; i < names.n && !found; i++) {
        char path[LRP_PATH];
        if (!msg_number(names.item[i], NULL) && !is_lastread_name(names.item[i]))
            continue;
        /* A directory that happens to be named 1.msg is not a message. */
        if (path_join(path, sizeof path, dir, names.item[i]) != 0) {
            strlist_free(&names);
            return -1;
        }
        if (path_is_dir(path))
            continue;
        found = 1;
    }
    strlist_free(&names);
    return found;
}

static int resolve_lastread(Msg *m)
{
    StrList names;
    size_t i;
    char hit[LRP_PATH];
    hit[0] = '\0';
    memset(&names, 0, sizeof names);
    if (dir_list(m->base, &names) != 0) {
        strlist_free(&names);
        return -1;
    }
    for (i = 0; i < names.n; i++) {
        if (!is_lastread_name(names.item[i]))
            continue;
        /* The compiled GoldED name wins when both spellings exist. */
        if (strcmp(names.item[i], MSG_LASTREAD) == 0) {
            snprintf(hit, sizeof hit, "%s", names.item[i]);
            break;
        }
        if (!hit[0])
            snprintf(hit, sizeof hit, "%s", names.item[i]);
    }
    strlist_free(&names);
    if (path_join(m->lr_path, sizeof m->lr_path, m->base, hit[0] ? hit : MSG_LASTREAD) != 0)
        return -1;
    return 0;
}

static int open_lastread(Msg *m)
{
    FILE *fp;
#ifdef _WIN32
    HANDLE h;
    int fd;
    DWORD e;
    h = CreateFileA(m->lr_path, GENERIC_READ | GENERIC_WRITE,
        m->exclusive ? 0 : FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        e = GetLastError();
        if (m->exclusive && e == ERROR_SHARING_VIOLATION) {
            log_debug(1, "%s: busy", m->lr_path);
            return 1;
        }
        log_msg("cannot open %s", m->lr_path);
        return -1;
    }
    fd = _open_osfhandle((intptr_t)h, _O_RDWR | _O_BINARY);
    if (fd < 0) {
        CloseHandle(h);
        return -1;
    }
    fp = _fdopen(fd, "r+b");
    if (!fp) {
        _close(fd);
        return -1;
    }
#else
    fp = fopen(m->lr_path, "r+b");
    if (!fp) {
        fp = fopen(m->lr_path, "w+b");
        if (!fp) {
            log_msg("cannot open %s", m->lr_path);
            return -1;
        }
    }
    if (m->exclusive) {
        int fd = fileno(fp);
        if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
            fclose(fp);
            log_debug(1, "%s: busy", m->lr_path);
            return 1;
        }
    }
#endif
    {
        int regular = file_is_regular(fp);
        if (regular != 1) {
            fclose(fp);
            log_msg("cannot open %s: %s", m->lr_path,
                regular == 0 ? "not a regular file" : "cannot inspect the open file");
            return -1;
        }
    }
    m->lock = fp;
    return 0;
}

int msg_open(Msg *m, const char *dir, int user, int exclusive)
{
    int area;
    memset(m, 0, sizeof *m);
    if (!dir || strlen(dir) >= sizeof m->base)
        return -1;
    if (user < 0 || user > 1000000)
        return -1;
    area = msg_area(dir);
    if (area < 0)
        return -1;
    if (area == 0) {
        log_debug(1, "%s: not a msg area", dir);
        return 2;
    }
    snprintf(m->base, sizeof m->base, "%s", dir);
    m->user = user;
    m->exclusive = exclusive ? 1 : 0;
    if (resolve_lastread(m) != 0)
        return -1;
    log_debug(1, "opened msg %s, lastread %s", m->base, m->lr_path);
    if (!m->exclusive)
        return 0;
    return open_lastread(m);
}

void msg_close(Msg *m)
{
    if (!m)
        return;
    if (m->lock) {
        fclose(m->lock);
        m->lock = NULL;
    }
}

static int lr_acquire(Msg *m, FILE **fp, int write)
{
    if (m->lock) {
        *fp = m->lock;
        return 0;
    }
    if (!write) {
        FILE *got;
        int saved;
        errno = 0;
        got = fopen(m->lr_path, "rb");
        if (got) {
            int regular = file_is_regular(got);
            if (regular != 1) {
                fclose(got);
                log_msg("cannot read %s: %s", m->lr_path,
                    regular == 0 ? "not a regular file" : "cannot inspect the open file");
                return -1;
            }
            *fp = got;
            return 0;
        }
        saved = errno;
        if (saved == ENOENT
#ifdef ENOTDIR
            || saved == ENOTDIR
#endif
        )
            return 1;
        log_msg("cannot read %s%s%s", m->lr_path,
            saved ? ": " : "", saved ? strerror(saved) : "");
        return -1;
    }
    *fp = fopen(m->lr_path, "r+b");
    if (!*fp) {
        *fp = fopen(m->lr_path, "w+b");
        if (!*fp) {
            log_msg("cannot write %s", m->lr_path);
            return -1;
        }
    }
    return 0;
}

static void lr_release(Msg *m, FILE *fp)
{
    if (fp && fp != m->lock)
        fclose(fp);
}

/* One line for the whole lastread. The star marks msguser, the same
 * way the Squish line marks squishuser. A missing file reads as 0. */
static void msg_debug_slots(Msg *m)
{
    FILE *fp;
    unsigned char b[2];
    char line[LRP_LINE];
    size_t used;
    long sz;
    long back = -1;
    int own = 0;
    int slot;
    int fit;
    int n;
    if (!log_debug_enabled(1))
        return;
    /* The exclusive open denies sharing. Read the slots through that
     * handle, or the probe would report a file that is already open. */
    if (m->lock) {
        back = ftell(m->lock);
        if (back < 0 || fseek(m->lock, 0, SEEK_SET) != 0)
            return;
        fp = m->lock;
    } else {
        fp = fopen(m->lr_path, "rb");
        if (!fp) {
            log_debug(1, "%s: no file, lastread read as 0", m->lr_path);
            return;
        }
        own = 1;
    }
    if (fseek(fp, 0, SEEK_END) != 0)
        goto done;
    sz = ftell(fp);
    if (sz < 0)
        goto done;
    if (sz < 2) {
        log_debug(1, "%s: %ld bytes, shorter than one slot, lastread read as 0", m->lr_path, sz);
        goto done;
    }
    if (fseek(fp, 0, SEEK_SET) != 0)
        goto done;
    n = snprintf(line, sizeof line, "%s:", m->lr_path);
    if (n < 0 || (size_t)n >= sizeof line)
        goto done;
    used = (size_t)n;
    slot = 0;
    fit = 1;
    while (fread(b, 1, 2, fp) == 2) {
        char piece[80];
        uint16_t v = rd_u16(b);
        int pn = snprintf(piece, sizeof piece, "%s slot %d, lastread %u%s",
            slot ? "," : "", slot, v, slot == m->user ? " *" : "");
        if (pn < 0)
            break;
        if (used + (size_t)pn + 8 >= sizeof line) {
            fit = 0;
            break;
        }
        memcpy(line + used, piece, (size_t)pn);
        used += (size_t)pn;
        line[used] = '\0';
        slot++;
    }
    if (!fit && used + 5 < sizeof line) {
        memcpy(line + used, " ...", 5);
        used += 4;
    }
    if (m->user >= slot) {
        char tail[80];
        int tn = snprintf(tail, sizeof tail,
            "; selected slot %d is past the end, read as 0", m->user);
        if (tn > 0 && used + (size_t)tn < sizeof line)
            memcpy(line + used, tail, (size_t)tn + 1);
    }
    log_debug(1, "%s", line);
done:
    if (own)
        fclose(fp);
    else if (back >= 0)
        fseek(m->lock, back, SEEK_SET);
}

int msg_read_lastread(Msg *m, uint32_t *msgno, int64_t *mtime)
{
    FILE *fp;
    unsigned char b[2];
    long need;
    int opened;
    if (!m)
        return -1;
    msg_debug_slots(m);
    if (mtime && path_mtime(m->lr_path, mtime) != 0)
        *mtime = 0;
    opened = lr_acquire(m, &fp, 0);
    if (opened == 1) {
        if (msgno)
            *msgno = 0;
        return 0;
    }
    if (opened != 0)
        return -1;
    need = (long)m->user * 2;
    if (fseek(fp, need, SEEK_SET) != 0) {
        log_msg("cannot read %s", m->lr_path);
        lr_release(m, fp);
        return -1;
    }
    if (fread(b, 1, 2, fp) != 2) {
        int failed = ferror(fp);
        lr_release(m, fp);
        if (failed) {
            log_msg("cannot read %s", m->lr_path);
            return -1;
        }
        if (msgno)
            *msgno = 0;
        return 0;
    }
    lr_release(m, fp);
    if (msgno)
        *msgno = rd_u16(b);
    return 0;
}

int msg_lastread_zero_reason(Msg *m, char *out, size_t cap)
{
    FILE *fp;
    long size;
    long need;
    if (!m || !out || cap == 0)
        return -1;
    out[0] = '\0';
    fp = fopen(m->lr_path, "rb");
    if (!fp) {
        snprintf(out, cap, "%s is missing", m->lr_path);
        return 0;
    }
    if (fseek(fp, 0, SEEK_END) != 0 || (size = ftell(fp)) < 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    need = (long)(m->user + 1) * 2;
    if (size == 0)
        snprintf(out, cap, "%s is empty", m->lr_path);
    else if (size < need)
        snprintf(out, cap, "%s has %ld bytes; msguser %d slot is absent or incomplete",
            m->lr_path, size, m->user);
    else
        snprintf(out, cap, "msguser %d slot in %s is zero", m->user, m->lr_path);
    return 0;
}

int msg_write_lastread(Msg *m, uint32_t msgno)
{
    FILE *fp;
    unsigned char b[2];
    long need;
    long have;
    int opened;
    int own;
    if (!m)
        return -1;
    /* GoldED stores the cursor in a 16-bit word. A wider number would
     * be truncated on the way into the file and land on the wrong message. */
    if (msgno > 65535) {
        log_msg("%s: message %u does not fit a msg lastread", m->base, msgno);
        return -1;
    }
    opened = lr_acquire(m, &fp, 1);
    if (opened != 0)
        return -1;
    own = (fp != m->lock);
    if (fseek(fp, 0, SEEK_END) != 0) {
        if (own)
            fclose(fp);
        return -1;
    }
    have = ftell(fp);
    need = (long)(m->user + 1) * 2;
    if (have < 0) {
        if (own)
            fclose(fp);
        return -1;
    }
    while (have < need) {
        unsigned char z = 0;
        if (fwrite(&z, 1, 1, fp) != 1) {
            if (own)
                fclose(fp);
            return -1;
        }
        have++;
    }
    wr_u16(b, (uint16_t)msgno);
    if (fseek(fp, (long)m->user * 2, SEEK_SET) != 0 || fwrite(b, 1, 2, fp) != 2) {
        if (own)
            fclose(fp);
        return -1;
    }
    if (file_sync(fp) != 0) {
        if (own)
            fclose(fp);
        return -1;
    }
    if (own && fclose(fp) != 0)
        return -1;
    log_debug(1, "wrote %s, slot %d, lastread %u", m->lr_path, m->user, msgno);
    return 0;
}

/* DOS date/time as GoldED reads an Opus stamp and as HPT stores
 * struct _stamp: date word, then time word. A zero stamp is "no date",
 * not 1980-00-00. A zone or point that is not a calendar date is
 * rejected, so an FTS-1 header is not mistaken for Opus. */
static int opus_stamp(uint16_t date, uint16_t tim, int64_t *out)
{
    int day, month, year, hour, min, sec;
    int64_t t;
    if (date == 0 && tim == 0)
        return 0;
    day = date & 31;
    month = (date >> 5) & 15;
    year = ((date >> 9) & 127) + 1980;
    hour = (tim >> 11) & 31;
    min = (tim >> 5) & 63;
    sec = (tim & 31) * 2;
    if (month < 1 || month > 12 || day < 1 || day > 31)
        return 0;
    if (hour > 23 || min > 59 || sec > 59)
        return 0;
    t = ymd_hms_unix(year, month, day, hour, min, sec);
    if (t < 0)
        return 0;
    *out = t;
    return 1;
}

/* FTS-0001 puts the message date in the 20-byte ASCII field at offset
 * 144, and HPT writes that field as well as the Opus stamp. The ASCII
 * field wins when it parses, because those same eight bytes are zone
 * and point in an FTS-1 header. An empty ASCII field falls through to
 * the Opus stamp GoldED displays by default and HPT stores at offset 176. */
static int64_t msg_date(const unsigned char *hdr)
{
    char ascii[21];
    int64_t t;
    memcpy(ascii, hdr + 144, 20);
    ascii[20] = '\0';
    t = parse_ftsc(ascii);
    if (t >= 0)
        return t;
    if (opus_stamp(rd_u16(hdr + 176), rd_u16(hdr + 178), &t))
        return t;
    return -1;
}

static int msg_path(const Msg *m, uint32_t msgno, char *dst, size_t cap)
{
    char name[16];
    if (snprintf(name, sizeof name, "%u.msg", msgno) >= (int)sizeof name)
        return -1;
    return path_join(dst, cap, m->base, name);
}

/* 0: header was a stored message. msgid may still be empty. 1: there
 * is no such file, or it is shorter than the 190-byte header. -1: the
 * read itself failed. */
static int read_msg(const char *path, char *msgid, size_t cap, int64_t *date)
{
    FILE *fp;
    unsigned char hdr[MSG_HDR_BYTES];
    unsigned char text[MSG_TEXT_CAP];
    size_t n;
    size_t got;
    int saved;
    if (msgid && cap)
        msgid[0] = '\0';
    if (date)
        *date = -1;
    errno = 0;
    fp = fopen(path, "rb");
    if (!fp) {
        saved = errno;
        if (saved == ENOENT
#ifdef ENOTDIR
            || saved == ENOTDIR
#endif
        )
            return 1;
        log_msg("cannot read %s%s%s", path,
            saved ? ": " : "", saved ? strerror(saved) : "");
        return -1;
    }
    if (fread(hdr, 1, MSG_HDR_BYTES, fp) != MSG_HDR_BYTES) {
        int failed = ferror(fp);
        fclose(fp);
        if (failed) {
            log_msg("cannot read %s", path);
            return -1;
        }
        return 1;
    }
    if (date)
        *date = msg_date(hdr);
    got = 0;
    while (got < sizeof text) {
        n = fread(text + got, 1, sizeof text - got, fp);
        got += n;
        if (n == 0)
            break;
        if (memchr(text, 0, got))
            break;
    }
    if (ferror(fp)) {
        fclose(fp);
        log_msg("cannot read %s", path);
        return -1;
    }
    fclose(fp);
    n = got;
    if (memchr(text, 0, got))
        n = (size_t)((unsigned char *)memchr(text, 0, got) - text);
    if (msgid && cap)
        kludge_msgid(text, n, msgid, cap);
    return 0;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a;
    uint32_t y = *(const uint32_t *)b;
    if (x < y)
        return -1;
    if (x > y)
        return 1;
    return 0;
}

/* Message numbers in the order GoldED scans after it sorts the names:
 * ascending file number, which is the order of the lastread value. */
static int list_numbers(const Msg *m, uint32_t **out, uint32_t *nmsg)
{
    StrList names;
    uint32_t *nums = NULL;
    uint32_t n = 0;
    uint32_t cap = 0;
    size_t i;
    *out = NULL;
    *nmsg = 0;
    memset(&names, 0, sizeof names);
    if (dir_list(m->base, &names) != 0) {
        strlist_free(&names);
        return -1;
    }
    for (i = 0; i < names.n; i++) {
        uint32_t num;
        uint32_t *grown;
        if (!msg_number(names.item[i], &num))
            continue;
        {
            char path[LRP_PATH];
            if (path_join(path, sizeof path, m->base, names.item[i]) != 0
                || path_is_dir(path))
                continue;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 16;
            grown = (uint32_t *)realloc(nums, cap * sizeof(uint32_t));
            if (!grown) {
                free(nums);
                strlist_free(&names);
                return -1;
            }
            nums = grown;
        }
        nums[n++] = num;
    }
    strlist_free(&names);
    if (n > 1)
        qsort(nums, n, sizeof(uint32_t), cmp_u32);
    *out = nums;
    *nmsg = n;
    return 0;
}

int msg_msgid_of(Msg *m, uint32_t msgno, char *msgid_out, size_t cap, int64_t *date)
{
    char path[LRP_PATH];
    int rc;
    if (msgid_out && cap)
        msgid_out[0] = '\0';
    if (!m)
        return -1;
    if (msgno == 0) {
        if (msgid_out && cap > 1)
            strcpy(msgid_out, "-");
        if (date)
            *date = -1;
        return 0;
    }
    if (msgno > 65535)
        return 1;
    if (msg_path(m, msgno, path, sizeof path) != 0)
        return -1;
    rc = read_msg(path, msgid_out, cap, date);
    if (rc != 0)
        return rc;
    if (!msgid_out || !msgid_out[0])
        return 1;
    return 0;
}

int msg_find_msgid(Msg *m, const char *msgid, int64_t target_date, SqHit *hit)
{
    uint32_t *nums = NULL;
    uint32_t n = 0;
    uint32_t i;
    if (!m || !hit)
        return -1;
    memset(hit, 0, sizeof *hit);
    hit->date = -1;
    hit->oldest = -1;
    hit->fallback_date = -1;
    if (!msgid || !msgid[0] || strcmp(msgid, "-") == 0) {
        hit->found = 1;
        hit->msgno = 0;
        return 0;
    }
    if (list_numbers(m, &nums, &n) != 0)
        return -1;
    for (i = 0; i < n && !hit->found; i++) {
        char path[LRP_PATH];
        char got[LRP_MSGID];
        int64_t date = -1;
        int rc;
        got[0] = '\0';
        if (msg_path(m, nums[i], path, sizeof path) != 0) {
            free(nums);
            return -1;
        }
        rc = read_msg(path, got, sizeof got, &date);
        if (rc < 0) {
            free(nums);
            return -1;
        }
        if (rc != 0)
            continue;
        if (date >= 0 && (hit->oldest < 0 || date < hit->oldest))
            hit->oldest = date;
        if (!hit->have_fallback) {
            if (target_date < 0 || (date >= 0 && date >= target_date)) {
                hit->have_fallback = 1;
                hit->fallback_msgno = nums[i];
                hit->fallback_date = date;
                snprintf(hit->fallback_msgid, sizeof hit->fallback_msgid, "%s",
                    got[0] ? got : "-");
            }
        }
        if (got[0] && strcmp(got, msgid) == 0) {
            hit->found = 1;
            hit->msgno = nums[i];
            hit->date = date;
        }
    }
    if (!hit->found && !hit->have_fallback && n > 0) {
        char path[LRP_PATH];
        char got[LRP_MSGID];
        int64_t date = -1;
        got[0] = '\0';
        if (msg_path(m, nums[n - 1], path, sizeof path) == 0
            && read_msg(path, got, sizeof got, &date) == 0) {
            hit->have_fallback = 1;
            hit->fallback_msgno = nums[n - 1];
            hit->fallback_date = date;
            snprintf(hit->fallback_msgid, sizeof hit->fallback_msgid, "%s",
                got[0] ? got : "-");
        }
    }
    free(nums);
    return 0;
}
