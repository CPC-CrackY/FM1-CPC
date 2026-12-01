/* SPDX-License-Identifier: GPL-3.0-only */
/* A very small test harness: CHECK(cond) counts and reports; the test's main returns check_done(). */
#pragma once
#include <stdio.h>
#include <stdlib.h>

static int check_n, check_bad;
#define CHECK(c)                                                                                  \
    do {                                                                                          \
        check_n++;                                                                                \
        if (!(c)) {                                                                               \
            check_bad++;                                                                          \
            if (check_bad <= 30)                                                                  \
                printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                             \
        }                                                                                         \
    } while (0)
#define CHECK_EQ(a, b)                                                                            \
    do {                                                                                          \
        long long a_ = (long long)(a), b_ = (long long)(b);                                       \
        check_n++;                                                                                \
        if (a_ != b_) {                                                                           \
            check_bad++;                                                                          \
            if (check_bad <= 30)                                                                  \
                printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, a_, b_); \
        }                                                                                         \
    } while (0)

static int check_done(const char *name)
{
    printf("%s: %d checks, %d failed\n", name, check_n, check_bad);
    return check_bad ? 1 : 0;
}
