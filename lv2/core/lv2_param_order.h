/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of omx-clap-host.
 *
 * omx-clap-host is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * omx-clap-host is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with omx-clap-host.  If not, see <http://www.gnu.org/licenses/>.
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */

/*
 * The listing order and the pages of an LV2 plugin's parameters (its control ports and its numeric patch parameters),
 * as the plugin's TTL declares them, read by Zynthian's generic rule, so that a panel here and a Zynthian page show the
 * same parameters in the same order. No plugin has a rule of its own: a plugin whose TTL is silent is given the missing
 * priorities and groups by an LV2 bundle of data beside it (an rdfs:seeAlso on its URI), never by a table here.
 *
 * Zynthian's generic rule (zynthian-ui tomita, zyngine/zynthian_lv2.py get_plugin_ports, zynthian_engine_jalv.py
 * get_lv2_controllers_dict, zynthian_engine.py): the control ports in port order, then the patch:writable parameters;
 * a controller's display priority is lv2:displayPriority plus 1000000 times its group's (pg:group) lv2:displayPriority;
 * the controllers are sorted by it, highest first, the sort stable. The page is the group (named by lv2:name, else
 * rdfs:label, else lv2:symbol); a parameter with no group is on none. Here the stable order's tie among the patch
 * parameters is their URIs (patch:writable is a set: lilv lists it in no order).
 *
 * Not the ids: a parameter's id stays what it is (the port, or the place in the URIs' order), so a session keeps its
 * mapping; this is the order the parameters are LISTED in (clap.params get_info), nothing else.
 */

#ifndef OMX_LV2_PARAM_ORDER_H
#define OMX_LV2_PARAM_ORDER_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "lv2_core.h"

/* the sort key of one listed parameter: its display priority negated (highest first); on a tie the control ports
 * before the patch parameters, as Zynthian lists them, then the port's index or the property's URI */
struct lv2_order_key
{
    int64_t a;
};

struct lv2_order_ctx
{
    uint32_t n_controls;
    const struct lv2_patch *patches;
    const struct lv2_order_key *keys;
};

static inline int lv2_order_cmp(const void *x, const void *y, void *arg)
{
    const struct lv2_order_ctx *c = arg;
    const uint32_t i = *(const uint32_t *)x, j = *(const uint32_t *)y;
    const struct lv2_order_key *p = &c->keys[i], *q = &c->keys[j];
    const int pi = i >= c->n_controls, pj = j >= c->n_controls;

    if (p->a != q->a)
        return p->a < q->a ? -1 : 1;
    if (pi != pj)
        return pi - pj;
    if (!pi)
        return i < j ? -1 : (i > j);
    return strcmp(c->patches[i - c->n_controls].uri, c->patches[j - c->n_controls].uri);
}

/* the key of one parameter: lv2:displayPriority plus a million times its group's, negated */
static inline struct lv2_order_key lv2_order_key_of(const struct lv2_order_meta *m)
{
    struct lv2_order_key k = { -((int64_t)m->gprio * 1000000 + m->prio) };

    return k;
}

/*
 * The listing order of a plugin's parameters: its control ports and its numeric patch parameters, as one list.
 * PRE:  `controls` holds nc control ports in port order, `patches` np parameters with uri set, each with its `order`
 *       read (prio, gprio); `list` has room for nc + np entries.
 * POST: list[0..nc+np) is a permutation of 0..nc+np-1: at each place, the parameter listed there, an index into
 *       controls below nc and into patches minus nc, by the rule above; returns 0, or -1 with `list` untouched when
 *       memory ran out.
 */
static inline int lv2_param_order(const struct lv2_control *controls, uint32_t nc, const struct lv2_patch *patches,
                                  uint32_t np, uint32_t *list)
{
    const uint32_t n = nc + np;
    struct lv2_order_key *keys = calloc(n ? n : 1u, sizeof(*keys));
    uint32_t i;

    if (!keys)
        return -1;
    for (i = 0; i < nc; i++)
        keys[i] = lv2_order_key_of(&controls[i].order);
    for (i = 0; i < np; i++)
        keys[nc + i] = lv2_order_key_of(&patches[i].order);
    for (i = 0; i < n; i++)
        list[i] = i;
    {
        struct lv2_order_ctx ctx = { nc, patches, keys };

        qsort_r(list, n, sizeof(*list), lv2_order_cmp, &ctx);
    }
    free(keys);
    return 0;
}

#endif
