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
static char *t_strdup(const char *s)
{
    char *p;

    if (++g_calls == g_fail_at)
        return NULL;
    p = strdup(s);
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
#define strdup t_strdup
#define free t_free
#include "lv2_param_order.h"
#undef calloc
#undef strdup
#undef free

static int g_failures;
#define CHECK(cond, ...) do { if (!(cond)) { g_failures++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } \
                              else { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define PT "https://www.modartt.com/lv2/Pianoteq9"

/* three Pianoteq parameters the table names (each takes a page from it) and one it does not */
static void fill(struct lv2_patch *p)
{
    static const char *const uris[] = { PT "#dynamics", PT "#volume", PT "#condition", PT "#not_in_the_table" };
    unsigned i;

    memset(p, 0, 4 * sizeof(*p));
    for (i = 0; i < 4; i++)
        p[i].uri = (char *)uris[i];
}

int main(void)
{
    struct lv2_control ctl[1];
    struct lv2_patch p[4];
    uint32_t list[5];
    int calls, at, got;

    /* the allocations an untroubled call makes, and its answer: a permutation, the table's pages taken */
    memset(ctl, 0, sizeof(ctl));
    fill(p);
    g_calls = 0;
    g_fail_at = 0;
    got = lv2_param_order(PT, ctl, 1, p, 4, list);
    calls = g_calls;
    CHECK(got == 0 && calls >= 5, "an untroubled order answers 0 (%d) after %d allocations", got, calls);
    CHECK(list[0] == 2 && list[1] == 3 && list[2] == 1 && list[3] == 0 && list[4] == 4,
          "the table's rows in its order, then the control port, then the parameter the table does not name");
    CHECK(p[1].order.group && strcmp(p[1].order.group, "Main") == 0, "a table row takes the table's page");
    for (unsigned i = 0; i < 4; i++)
        t_free(p[i].order.group);
    CHECK(g_live == 0, "nothing left but the pages it handed over (%d)", g_live);

    /* each allocation failing in turn: -1, nothing leaked, no page handed over */
    for (at = 1; at <= calls; at++)
    {
        fill(p);
        g_calls = 0;
        g_fail_at = at;
        g_live = 0;
        got = lv2_param_order(PT, ctl, 1, p, 4, list);
        CHECK(got == -1, "allocation %d of %d failing answers -1 (%d)", at, calls, got);
        CHECK(g_live == 0, "allocation %d failing leaks nothing (%d live)", at, g_live);
        CHECK(!p[0].order.group && !p[1].order.group && !p[2].order.group && !p[3].order.group,
              "allocation %d failing hands no page over", at);
    }
    if (g_failures)
    {
        printf("lv2 param order test FAILED (%d)\n", g_failures);
        return 1;
    }
    printf("lv2 param order test ok\n");
    return 0;
}
