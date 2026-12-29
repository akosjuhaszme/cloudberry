// SPDX-License-Identifier: MIT
#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static int result(const char *name)
{
    if (!failures)
        printf("%s: all tests passed\n", name);
    return failures ? 1 : 0;
}

#endif
