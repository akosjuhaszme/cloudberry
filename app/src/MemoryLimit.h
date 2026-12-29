// SPDX-License-Identifier: MIT
#ifndef MEMORYLIMIT_H
#define MEMORYLIMIT_H

#include <QString>
#include <sys/resource.h>

// How much memory the system allows this program. A background program gets it from the
// _sys_headless_... permission in bar-descriptor.xml; if the phone does not honour that
// permission, this is where it shows.
inline QString memoryLimitText()
{
    struct rlimit limit;
    if (getrlimit(RLIMIT_DATA, &limit) != 0)
        return QString::fromLatin1("memory limit unknown");
    if (limit.rlim_cur == RLIM_INFINITY)
        return QString::fromLatin1("no memory limit");
    return QString::fromLatin1("memory limit %1 MB").arg(double(limit.rlim_cur) / (1024 * 1024), 0, 'f', 0);
}

#endif
