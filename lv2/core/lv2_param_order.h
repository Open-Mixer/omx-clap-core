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
 * The order and the pages of an LV2 plugin's numeric patch parameters, as Zynthian lists them, so that a panel here
 * and a Zynthian page show the same parameters in the same order.
 *
 * Zynthian's generic rule (zynthian-ui tomita, zyngine/zynthian_lv2.py get_plugin_ports, zynthian_engine_jalv.py
 * get_lv2_controllers_dict, zynthian_engine.py): the control ports in port order, then the patch:writable parameters;
 * a controller's display priority is lv2:displayPriority plus 1000000 times its group's (pg:group) lv2:displayPriority;
 * the controllers are sorted by it, highest first, the sort stable; the pages are the groups (lv2:symbol, named by
 * lv2:name, else rdfs:label) in the order each first appears. A parameter with no group is on "Params".
 * Here the stable order's tie is the parameters' URIs (patch:writable is a set: lilv lists it in no order), and the
 * group is the CLAP parameter's module, which the standard pages group by in the order each first appears.
 *
 * Nothing here knows a plugin: a plugin whose own TTL lacks an order or groups is given them by a TTL beside it (an
 * LV2 extension bundle whose manifest names the plugin, a data bundle as lv2_locate_data reads it), and this rule
 * reads the merged data.
 *
 * Not the ids: a parameter's id stays its place in the URIs' order (read_patches), so a session keeps its mapping; this
 * is the order the parameters are LISTED in (clap.params get_info), nothing else.
 */

#ifndef OMX_LV2_PARAM_ORDER_H
#define OMX_LV2_PARAM_ORDER_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "lv2_core.h"

/* the sort key of one listed parameter: the priority negated, so that the highest comes first; then the kind (the
 * control ports before the patch parameters, as Zynthian lists them), then the port's index or the property's URI */
struct lv2_order_ctx
{
    uint32_t n_controls;
    const struct lv2_patch *patches;
    const int64_t *keys;
};

static inline int lv2_order_cmp(const void *x, const void *y, void *arg)
{
    const struct lv2_order_ctx *c = arg;
    const uint32_t i = *(const uint32_t *)x, j = *(const uint32_t *)y;
    const int pi = i >= c->n_controls, pj = j >= c->n_controls;

    if (c->keys[i] != c->keys[j])
        return c->keys[i] < c->keys[j] ? -1 : 1;
    if (pi != pj)
        return pi - pj;
    if (!pi)
        return i < j ? -1 : (i > j);
    return strcmp(c->patches[i - c->n_controls].uri, c->patches[j - c->n_controls].uri);
}

static inline int64_t lv2_order_key_of(const struct lv2_order_meta *m)
{
    return -((int64_t)m->gprio * 1000000 + m->prio);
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
    int64_t *keys = calloc(n ? n : 1u, sizeof(*keys));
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
