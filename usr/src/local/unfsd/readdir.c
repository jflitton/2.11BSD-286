/*
 * UNFS3 readdir routine
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include <sys/dir.h>

#include "nfs.h"
#include "readdir.h"
#include "error.h"

/*
 * static READDIR3resok size with XDR overhead
 *
 * 88 bytes attributes, 8 bytes verifier, 4 bytes value_follows for
 * first entry, 4 bytes eof flag
 */
#define RESOK_SIZE 104

/*
 * static entry3 size with XDR overhead
 *
 * 8 bytes fileid, 4 bytes name length, 8 bytes cookie, 4 byte value_follows
 */
#define ENTRY_SIZE 24

/* 80286: how much of the directory is read at once */
#define READ_SIZE (2 * DIRBLKSIZ)

/*
 * perform a READDIR operation
 *
 * 80286: unfs3 counts entries, and so reads the directory from its start
 * for each request.  As in the kernels of Net/2 and 4.4BSD, a cookie is the
 * place in the directory where the next entry begins.  An entry never moves
 * to another block of DIRBLKSIZ bytes, but when its neighbour is removed the
 * place can come to lie inside an entry.  So the block is read from its start
 * and what begins before the cookie is skipped.
 *
 * The entries are made in the part of the request's buffer that a READDIR
 * request does not reach.
 */
nfsstat3 read_dir(const char *path, cookie3 cookie, count3 count,
                  dirlist3 *reply)
{
    static long buf[READ_SIZE / sizeof(long)];
    char *out = svctcp_inbuf + SVCTCP_ARGSIZE;
    long *lp = (long *) out;
    struct direct *entry;
    u_int room, used = 0, name_size;
    int fd, size, loc;
    long start;

    if (count > NFS_MAXDATA)
        count = NFS_MAXDATA;
    if (count < RESOK_SIZE)
        return NFS3ERR_TOOSMALL;
    room = (u_int) count - RESOK_SIZE;

    reply->eof = TRUE;
    reply->entries_val = out;

    if ((fd = open((char *) path, O_RDONLY, 0)) == -1)
        return object_err();

    /* past the end of any directory */
    if (cookie > MAXFILESIZE)
        cookie = MAXFILESIZE;
    start = cookie & ~(long) (DIRBLKSIZ - 1);
    if (start != 0)
        lseek(fd, start, L_SET);

    while ((size = read(fd, (char *) buf, READ_SIZE)) > 0) {
        for (loc = 0; loc < size; loc += entry->d_reclen) {
            entry = (struct direct *) ((char *) buf + loc);
            if (entry->d_reclen == 0) {
                /* the directory is damaged */
                close(fd);
                return NFS3ERR_IO;
            }
            if (entry->d_ino == 0 || start + loc < (long) cookie)
                continue;

            name_size = RNDUP(entry->d_namlen);
            if (used + ENTRY_SIZE + name_size > room) {
                close(fd);
                if (used == 0)
                    return NFS3ERR_TOOSMALL;
                *lp = 0;
                reply->eof = FALSE;
                reply->entries_len = used + BYTES_PER_XDR_UNIT;
                return NFS3_OK;
            }
            used += ENTRY_SIZE + name_size;

            IXDR_PUT_BOOL(lp, TRUE);
            *lp++ = 0;
            IXDR_PUT_U_LONG(lp, (u_long) entry->d_ino);
            IXDR_PUT_U_LONG(lp, (u_long) entry->d_namlen);
            lp[name_size / BYTES_PER_XDR_UNIT - 1] = 0;
            memcpy((char *) lp, entry->d_name, entry->d_namlen);
            lp += name_size / BYTES_PER_XDR_UNIT;
            *lp++ = 0;
            IXDR_PUT_U_LONG(lp, start + loc + entry->d_reclen);
        }
        start += size;
    }

    if (size == -1) {
        close(fd);
        return object_err();
    }
    close(fd);
    *lp = 0;
    reply->entries_len = used + BYTES_PER_XDR_UNIT;
    return NFS3_OK;
}
