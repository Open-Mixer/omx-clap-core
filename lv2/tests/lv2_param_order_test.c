/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */

/*
 * lv2_param_order's out-of-memory path (lv2_param_order.h): any of its allocations failing answers -1, frees what it
 * had taken and leaves the parameters as they were; lv2_world.c turns that -1 into LV2_CODE_NO_REALISATION. Every
 * allocation the order makes is counted, the Nth is failed, and the live count must be back to zero after each call.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the allocator the header calls: the Nth calloc or strdup fails, the live allocations are counted */
static int g_calls, g_fail_at, g_live;
static void *t_calloc(size_t n, size_t s)
{
    void *p;

    if (++g_calls == g_fail_at)
        return NULL;
    p = calloc(n, s);
    if (p)
        g_live++;
    return p;
}
static void t_free(void *p)
{
    if (p)
        g_live--;
    free(p);
}
#define calloc t_calloc
#define free t_free
#include "lv2_param_order.h"
#undef calloc
#undef free

static int g_failures;
#define CHECK(cond, ...) do { if (!(cond)) { g_failures++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } \
                              else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* four patch parameters, three of them with a display priority (the highest first) and one with none */
static void fill(struct lv2_patch *p)
{
    static const char *const uris[] = { "urn:t#dynamics", "urn:t#volume", "urn:t#condition", "urn:t#plain" };
    static const int32_t prio[] = { 2, 3, 1, 0 };
    unsigned i;

    memset(p, 0, 4 * sizeof(*p));
    for (i = 0; i < 4; i++)
    {
        p[i].uri = (char *)uris[i];
        p[i].order.prio = prio[i];
    }
}

int main(void)
{
    struct lv2_control ctl[1];
    struct lv2_patch p[4];
    uint32_t list[5];
    int calls, at, got;

    /* the allocations an untroubled call makes, and its answer: a permutation, the priorities first */
    memset(ctl, 0, sizeof(ctl));
    fill(p);
    g_calls = 0;
    g_fail_at = 0;
    got = lv2_param_order(ctl, 1, p, 4, list);
    calls = g_calls;
    CHECK(got == 0 && calls >= 1, "an untroubled order answers 0 (%d) after %d allocations", got, calls);
    CHECK(list[0] == 2 && list[1] == 1 && list[2] == 3 && list[3] == 0 && list[4] == 4,
          "the priorities highest first (volume, dynamics, condition), then the control port, then the parameter with none");
    CHECK(g_live == 0, "nothing left allocated (%d)", g_live);

    /* each allocation failing in turn: -1, nothing leaked, the list untouched */
    for (at = 1; at <= calls; at++)
    {
        fill(p);
        memset(list, 0xff, sizeof(list));
        g_calls = 0;
        g_fail_at = at;
        g_live = 0;
        got = lv2_param_order(ctl, 1, p, 4, list);
        CHECK(got == -1, "allocation %d of %d failing answers -1 (%d)", at, calls, got);
        CHECK(g_live == 0, "allocation %d failing leaks nothing (%d live)", at, g_live);
        CHECK(list[0] == 0xffffffffu, "allocation %d failing leaves the list untouched", at);
    }
    if (g_failures)
    {
        printf("lv2 param order test FAILED (%d)\n", g_failures);
        return 1;
    }
    printf("lv2 param order test ok\n");
    return 0;
}
