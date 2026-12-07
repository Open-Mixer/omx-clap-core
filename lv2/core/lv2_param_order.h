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
 * Pianoteq has its own: Zynthian's native engine (zynthian_engine_pianoteq.py, pt_ctrl_map) lists its parameters by
 * name on named pages, in an order of its own. A Pianoteq LV2 parameter whose URI ends in a name of that table is
 * listed at the table's place and on the table's page; the others follow, in the plugin's own group order (the order
 * dsp.ttl declares its pg:Group nodes in), each on its LV2 group.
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

/* the plugin URIs this table is for: a Pianoteq 8, 9 or later, trial, standard or pro */
#define LV2_ORDER_PIANOTEQ_PREFIX "https://www.modartt.com/lv2/Pianoteq"

/* Zynthian's pt_ctrl_map, generated from zynthian-ui at the commit the header pins (tools/gen-pianoteq-order.py, make
 * param-order-check): the parameter's name and its page, in the order Zynthian lists them. Two of its rows name no
 * Pianoteq 9 LV2 parameter (output_mode, reverb_pre_delay: Zynthian spells it with a hyphen): they are kept as Zynthian
 * has them. */
#include "lv2_param_order_pianoteq.h"

/* the group symbols of Pianoteq 9's dsp.ttl, in the order it declares the groups */
static const char *const LV2_ORDER_PIANOTEQ_GROUPS[] =
{
    "paramgroup_main", "paramgroup_tuning", "paramgroup_output", "paramgroup_voicing", "paramgroup_pedals",
    "paramgroup_design", "paramgroup_bounce", "paramgroup_fx1", "paramgroup_fx2", "paramgroup_fx3", "paramgroup_reverb",
    "paramgroup_limiter", "paramgroup_action", "paramgroup_notefx", "paramgroup_guitar",
};

#define LV2_ORDER_ROWS_N (sizeof(LV2_ORDER_PIANOTEQ_ROWS) / sizeof(LV2_ORDER_PIANOTEQ_ROWS[0]))
#define LV2_ORDER_GROUPS_N (sizeof(LV2_ORDER_PIANOTEQ_GROUPS) / sizeof(LV2_ORDER_PIANOTEQ_GROUPS[0]))

/* the table row a parameter's URI names, or -1: the end of the URI after its last ':', '#' or '/', '-' read as '_' */
static inline int lv2_order_row_of(const char *uri)
{
    const char *tail = uri;
    const char *c;
    size_t i, n;

    for (c = uri; *c; c++)
        if (*c == ':' || *c == '#' || *c == '/')
            tail = c + 1;
    n = strlen(tail);
    for (i = 0; i < LV2_ORDER_ROWS_N; i++)
        if (strlen(LV2_ORDER_PIANOTEQ_ROWS[i].name) == n)
        {
            size_t k;

            for (k = 0; k < n && (tail[k] == '-' ? '_' : tail[k]) == LV2_ORDER_PIANOTEQ_ROWS[i].name[k]; k++)
                ;
            if (k == n)
                return (int)i;
        }
    return -1;
}

/* where a group symbol is in the plugin's declared group order: the index, or the count for a symbol it does not list */
static inline size_t lv2_order_group_rank(const char *symbol)
{
    size_t i;

    for (i = 0; symbol && i < LV2_ORDER_GROUPS_N; i++)
        if (strcmp(symbol, LV2_ORDER_PIANOTEQ_GROUPS[i]) == 0)
            return i;
    return LV2_ORDER_GROUPS_N;
}

/* the sort key of one listed parameter: a listing position is the lexicographic order of tier and a, then the kind (the
 * control ports before the patch parameters, as Zynthian lists them), then the port's index or the property's URI */
struct lv2_order_key
{
    int64_t tier;       // Pianoteq: 0 a table row, 1 the rest; otherwise 0
    int64_t a;          // the table row; Pianoteq's rest: the group's declared rank; otherwise the priority negated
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

    if (p->tier != q->tier)
        return p->tier < q->tier ? -1 : 1;
    if (p->a != q->a)
        return p->a < q->a ? -1 : 1;
    if (pi != pj)
        return pi - pj;
    if (!pi)
        return i < j ? -1 : (i > j);
    return strcmp(c->patches[i - c->n_controls].uri, c->patches[j - c->n_controls].uri);
}

/* the key of one parameter that no Pianoteq table row names */
static inline struct lv2_order_key lv2_order_key_of(int pianoteq, const struct lv2_order_meta *m)
{
    struct lv2_order_key k = { 0, 0 };

    if (pianoteq)
    {
        k.tier = 1;
        k.a = (int64_t)lv2_order_group_rank(m->group_symbol);
    }
    else
        k.a = -((int64_t)m->gprio * 1000000 + m->prio);
    return k;
}

/*
 * The listing order of a plugin's parameters: its control ports and its numeric patch parameters, as one list.
 * PRE:  `controls` holds nc control ports in port order, `patches` np parameters with uri set, each with its `order`
 *       read (prio, gprio, group_symbol; group_symbol may be NULL); `list` has room for nc + np entries; plugin_uri may
 *       be NULL.
 * POST: list[0..nc+np) is a permutation of 0..nc+np-1: at each place, the parameter listed there, an index into
 *       controls below nc and into patches minus nc, by the rule above. For a Pianoteq URI, a patch parameter that is
 *       in the table has its `order.group` replaced by the table's page (a new string; the old one is freed); returns 0,
 *       or -1 with every parameter and `list` untouched when memory ran out.
 */
static inline int lv2_param_order(const char *plugin_uri, const struct lv2_control *controls, uint32_t nc,
                                  struct lv2_patch *patches, uint32_t np, uint32_t *list)
{
    const int pianoteq = plugin_uri && strncmp(plugin_uri, LV2_ORDER_PIANOTEQ_PREFIX, sizeof(LV2_ORDER_PIANOTEQ_PREFIX) - 1) == 0;
    const uint32_t n = nc + np;
    struct lv2_order_key *keys = calloc(n ? n : 1u, sizeof(*keys));
    char **pages = calloc(np ? np : 1u, sizeof(*pages));
    uint32_t i;

    if (!keys || !pages)
    {
        free(keys);
        free(pages);
        return -1;
    }
    for (i = 0; i < nc; i++)
        keys[i] = lv2_order_key_of(pianoteq, &controls[i].order);
    for (i = 0; i < np; i++)
    {
        const int row = pianoteq ? lv2_order_row_of(patches[i].uri) : -1;

        if (row >= 0)
        {
            pages[i] = strdup(LV2_ORDER_PIANOTEQ_ROWS[row].page);
            if (!pages[i])
            {
                for (i = 0; i < np; i++)
                    free(pages[i]);
                free(keys);
                free(pages);
                return -1;
            }
            keys[nc + i].a = row;
        }
        else
            keys[nc + i] = lv2_order_key_of(pianoteq, &patches[i].order);
    }
    for (i = 0; i < n; i++)
        list[i] = i;
    {
        struct lv2_order_ctx ctx = { nc, patches, keys };

        qsort_r(list, n, sizeof(*list), lv2_order_cmp, &ctx);
    }
    for (i = 0; i < np; i++)
        if (pages[i])
        {
            free(patches[i].order.group);
            patches[i].order.group = pages[i];
        }
    free(keys);
    free(pages);
    return 0;
}

#endif
