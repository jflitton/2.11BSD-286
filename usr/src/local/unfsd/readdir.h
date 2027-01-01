/*
 * UNFS3 readdir routine
 * (C) 2003, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef UNFS3_READDIR_H
#define UNFS3_READDIR_H

nfsstat3 read_dir(const char *path, cookie3 cookie, count3 count,
                  dirlist3 *reply);

#endif
