/*
    Copyright (C) 1995-2014, The AROS Development Team. All rights reserved.
*/

/* These two are needed for some definitions in emul_host.h */
#include <sys/select.h>
#include <sys/statfs.h>

/* This prevents redefinition of struct timeval */
#define _AROS_TYPES_TIMEVAL_S_H_

#include <aros/debug.h>

#include "emul_intern.h"
#include "emul_unix.h"

#define is_special_dir(x) (x[0] == '.' && (!x[1] || (x[1] == '.' && !x[2])))

/*
 * Bionic lacks seekdir() and telldir(), so we use the same approach as
 * in Windows version. See comments there for explaination.
 */
struct dirent *ReadDir(struct emulbase *emulbase, struct filehandle *fh, IPTR *dirpos)
{
    struct dirent *dir;

    /* Directories are closed when they aren't being read, see ReleaseDir() in emul_host.c */
    if (!fh->fd)
    {
        fh->fd = emulbase->pdata.SysIFace->opendir(fh->hostname);
        fh->ph.dirpos = 0;
        if (!fh->fd)
            return NULL;
    }

    D(bug("[emul] Current dirpos %lu, requested %lu\n", fh->ph.dirpos, *dirpos));
    if (fh->ph.dirpos > *dirpos)
    {
        D(bug("[emul] Resetting search handle\n"));

        /* The same as DoRewindDir(), just do not torture a semaphore */
        emulbase->pdata.SysIFace->rewinddir(fh->fd);
        fh->ph.dirpos = 0;
    }

    do
    {
        do
        {
            dir = emulbase->pdata.SysIFace->readdir(fh->fd);
            if (!dir)
            {
                /* The caller checks this in order to distinguish between an error and the end */
                int err = *emulbase->pdata.errnoPtr;

                emulbase->pdata.SysIFace->closedir(fh->fd);
                fh->fd = NULL;
                fh->ph.dirpos = 0;
                *emulbase->pdata.errnoPtr = err;

                return NULL;
            }

            fh->ph.dirpos++;
            D(bug("[emul] Found %s, position %lu\n", dir->d_name, fh->ph.dirpos));
        } while (fh->ph.dirpos <= *dirpos);

        (*dirpos)++;
        D(bug("[emul] New dirpos: %lu\n", *dirpos));

    } while (is_special_dir(dir->d_name));

    return dir;
}
