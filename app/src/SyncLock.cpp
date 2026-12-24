// SPDX-License-Identifier: MIT
#include "SyncLock.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static const long kMaxAge = 600; // seconds

static long owner(const char *path)
{
    char buf[32];
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    const ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    buf[n > 0 ? n : 0] = 0;
    return atol(buf);
}

static bool isHeld(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return false;
    const long age = long(time(0) - st.st_mtime);
    if (age > kMaxAge || age < -kMaxAge) // the clock may have been set back
        return false;
    const long pid = owner(path);
    if (pid <= 0)
        return age < 5; // just being written by the other process
    return pid != long(getpid()) && (kill(pid_t(pid), 0) == 0 || errno != ESRCH);
}

bool syncLockAcquire(const char *path)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        const int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd >= 0) {
            char buf[32];
            snprintf(buf, sizeof buf, "%ld", long(getpid()));
            const bool ok = write(fd, buf, strlen(buf)) == ssize_t(strlen(buf));
            close(fd);
            if (!ok)
                unlink(path);
            return ok;
        }
        if (errno != EEXIST || isHeld(path))
            return false;
        unlink(path);
    }
    return false;
}

void syncLockRelease(const char *path)
{
    if (owner(path) == long(getpid()))
        unlink(path);
}
