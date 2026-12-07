/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */

/*
 * lv2_param_order (lv2_param_order.h): its one allocation failing answers -1 and leaves `list` untouched, which
 * lv2_world.c turns into LV2_CODE_NO_REALISATION; untroubled, it lists the control ports and the patch parameters as
 * one list by Zynthian's generic rule. Every allocation the order makes is counted; the Nth is failed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the allocator the header calls: the Nth calloc fails, the live allocations are counted */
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

int main(void)
{
    struct lv2_control ctl[2];
    struct lv2_patch p[3];
    uint32_t list[5], k;
    int calls, at, got;

    memset(ctl, 0, sizeof(ctl));
    memset(p, 0, sizeof(p));
    // a control in a group of priority 2, a plain control; patches: b (prio 7), a (no priority), c (group 2, prio 1)
    ctl[0].order.gprio = 2;
    p[0].uri = (char *)"urn:t#b";
    p[0].order.prio = 7;
    p[1].uri = (char *)"urn:t#a";
    p[2].uri = (char *)"urn:t#c";
    p[2].order.gprio = 2;
    p[2].order.prio = 1;

    g_calls = 0;
    g_fail_at = 0;
    got = lv2_param_order(ctl, 2, p, 3, list);
    calls = g_calls;
    CHECK(got == 0 && calls == 1 && g_live == 0, "an untroubled order answers 0 (%d) after %d allocation, none left (%d)",
          got, calls, g_live);
    CHECK(list[0] == 4 && list[1] == 0 && list[2] == 2 && list[3] == 1 && list[4] == 3,
          "highest priority first (c, the grouped control, b), then on the tie the control before the patches, then URIs");

    for (at = 1; at <= calls; at++)
    {
        for (k = 0; k < 5; k++)
            list[k] = 99u;
        g_calls = 0;
        g_fail_at = at;
        g_live = 0;
        got = lv2_param_order(ctl, 2, p, 3, list);
        CHECK(got == -1 && g_live == 0, "allocation %d failing answers -1 (%d) and leaks nothing (%d live)", at, got, g_live);
        CHECK(list[0] == 99u && list[4] == 99u, "allocation %d failing leaves the list untouched", at);
    }
    if (g_failures)
    {
        printf("lv2 param order test FAILED (%d)\n", g_failures);
        return 1;
    }
    printf("lv2 param order test ok\n");
    return 0;
}
