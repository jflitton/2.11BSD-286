/*
 * UNFS3 error translation
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef UNFS3_ERROR_H
#define UNFS3_ERROR_H

nfsstat3 join(nfsstat3, nfsstat3);
nfsstat3 join3(nfsstat3, nfsstat3, nfsstat3);

nfsstat3 name_err(void);
nfsstat3 object_err(void);

#endif
