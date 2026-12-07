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

/* Zynthian's pt_ctrl_map, tomita 87e4e688: the parameter's name (the end of its URI, '-' written '_') and its page, in
 * the order Zynthian lists them. Two of the 105 rows name no Pianoteq 9 LV2 parameter (output_mode, reverb_pre_delay is
 * the one spelt with a hyphen there): they are kept as Zynthian has them. */
static const struct lv2_order_row { const char *name; const char *page; } LV2_ORDER_PIANOTEQ_ROWS[] =
{
    { "volume", "Main" },
    { "condition", "Main" },
    { "dynamics", "Main" },
    { "post_effect_gain", "Main" },
    { "output_mode", "Settings" },
    { "aftertouch", "Settings" },
    { "diapason", "Settings" },
    { "pitch_bend", "Settings" },
    { "keyboard_range_switch", "Advanced" },
    { "mute", "Action" },
    { "damper_noise", "Action" },
    { "pedal_noise", "Action" },
    { "key_release_noise", "Action" },
    { "sustain_pedal", "Pedals 1" },
    { "sostenuto_pedal", "Pedals 1" },
    { "soft_pedal", "Pedals 1" },
    { "harmonic_pedal", "Pedals 1" },
    { "rattle_pedal", "Pedals 2" },
    { "lute_stop_pedal", "Pedals 2" },
    { "celeste_pedal", "Pedals 2" },
    { "mozart_rail", "Pedals 2" },
    { "super_sostenuto", "Pedals 3" },
    { "pinch_harmonic_pedal", "Pedals 3" },
    { "glissando_pedal", "Pedals 3" },
    { "reversed_sustain", "Pedals 3" },
    { "mic_1_mic_switch", "Mic 1" },
    { "mic_1_bus_1_volume", "Mic 1" },
    { "mic_1_bus_1_pan", "Mic 1" },
    { "mic_2_mic_switch", "Mic 2" },
    { "mic_2_bus_1_volume", "Mic 2" },
    { "mic_2_bus_1_pan", "Mic 2" },
    { "mic_3_mic_switch", "Mic 3" },
    { "mic_3_bus_1_volume", "Mic 3" },
    { "mic_3_bus_1_pan", "Mic 3" },
    { "mic_4_mic_switch", "Mic 4" },
    { "mic_4_bus_1_volume", "Mic 4" },
    { "mic_4_bus_1_pan", "Mic 4" },
    { "bounce_switch", "Mallet Bounce 1" },
    { "bounce_delay", "Mallet Bounce 1" },
    { "bounce_sync", "Mallet Bounce 1" },
    { "bounce_sync_speed", "Mallet Bounce 1" },
    { "bounce_velocity_sensitivity", "Mallet Bounce 2" },
    { "bounce_delay_loss", "Mallet Bounce 2" },
    { "bounce_velocity_loss", "Mallet Bounce 2" },
    { "bounce_humanization", "Mallet Bounce 2" },
    { "harpsichord_register_1", "Hapsichord" },
    { "harpsichord_register_2", "Hapsichord" },
    { "harpsichord_register_3", "Hapsichord" },
    { "clavinet_low_mic", "Clavinet" },
    { "clavinet_high_mic", "Clavinet" },
    { "guitar_legato", "Guitar" },
    { "guitar_easy_fingering", "Guitar" },
    { "virtuosity", "Guitar" },
    { "fret", "Guitar" },
    { "guitar_body", "Guitar 2" },
    { "nfx_lfo_rate", "NoteFX - Modulation 1" },
    { "nfx_onset_duration", "NoteFX - Modulation 1" },
    { "nfx_lfo_shape", "NoteFX - Modulation 1" },
    { "nfx_lfo_skew", "NoteFX - Modulation 1" },
    { "nfx_lfo_phase", "NoteFX - Modulation 2" },
    { "nfx_lfo_phase_locked", "NoteFX - Modulation 2" },
    { "attack_envelope", "NoteFX - Modulation 2" },
    { "nfx_vibrato", "NoteFX - Vibr & Trem" },
    { "nfx_vibrato_offset", "NoteFX - Vibr & Trem" },
    { "nfx_tremolo_depth", "NoteFX - Vibr & Trem" },
    { "nfx_tremolo_phase", "NoteFX - Vibr & Trem" },
    { "reverb_switch", "Reverb 1" },
    { "reverb_duration", "Reverb 1" },
    { "reverb_mix", "Reverb 1" },
    { "room_dimensions", "Reverb 1" },
    { "reverb_pre_delay", "Reverb 2" },
    { "reverb_early_reflections", "Reverb 2" },
    { "reverb_tone", "Reverb 2" },
    { "limiter_switch", "Limiter" },
    { "limiter_sharpness", "Limiter" },
    { "limiter_threshold", "Limiter" },
    { "limiter_gain", "Limiter" },
    { "equalizer_switch", "FX Switches" },
    { "effect_1_switch", "FX Switches" },
    { "effect_2_switch", "FX Switches" },
    { "effect_3_switch", "FX Switches" },
    { "effect_1_param_1", "FX1-1" },
    { "effect_1_param_2", "FX1-1" },
    { "effect_1_param_3", "FX1-1" },
    { "effect_1_param_4", "FX1-1" },
    { "effect_1_param_5", "FX1-2" },
    { "effect_1_param_6", "FX1-2" },
    { "effect_1_param_7", "FX1-2" },
    { "effect_1_param_8", "FX1-2" },
    { "effect_2_param_1", "FX2-1" },
    { "effect_2_param_2", "FX2-1" },
    { "effect_2_param_3", "FX2-1" },
    { "effect_2_param_4", "FX2-1" },
    { "effect_2_param_5", "FX2-2" },
    { "effect_2_param_6", "FX2-2" },
    { "effect_2_param_7", "FX2-2" },
    { "effect_2_param_8", "FX2-2" },
    { "effect_3_param_1", "FX3-1" },
    { "effect_3_param_2", "FX3-1" },
    { "effect_3_param_3", "FX3-1" },
    { "effect_3_param_4", "FX3-1" },
    { "effect_3_param_5", "FX3-2" },
    { "effect_3_param_6", "FX3-2" },
    { "effect_3_param_7", "FX3-2" },
    { "effect_3_param_8", "FX3-2" },
};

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

/* the sort key of one patch parameter: a listing position is the lexicographic order of tier and a, then the URI */
struct lv2_order_key
{
    int64_t tier;       // Pianoteq: 0 a table row, 1 the rest; otherwise 0
    int64_t a;          // the table row; Pianoteq's rest: the group's declared rank; otherwise the priority negated
};

struct lv2_order_ctx
{
    const struct lv2_patch *patches;
    const struct lv2_order_key *keys;
};

static inline int lv2_order_cmp(const void *x, const void *y, void *arg)
{
    const struct lv2_order_ctx *c = arg;
    const uint32_t i = *(const uint32_t *)x, j = *(const uint32_t *)y;
    const struct lv2_order_key *p = &c->keys[i], *q = &c->keys[j];

    if (p->tier != q->tier)
        return p->tier < q->tier ? -1 : 1;
    if (p->a != q->a)
        return p->a < q->a ? -1 : 1;
    return strcmp(c->patches[i].uri, c->patches[j].uri);
}

/*
 * The listing order of a plugin's numeric patch parameters.
 * PRE:  `patches` holds n parameters with uri set and prio, gprio and group_symbol read (group_symbol may be NULL);
 *       `list` has room for n entries; plugin_uri may be NULL.
 * POST: list[0..n) is a permutation of 0..n-1: the index in `patches` of the parameter listed at each place, by the
 *       rule above. For a Pianoteq URI, a parameter that is in the table has its `group` replaced by the table's page
 *       (a new string; the old one is freed); returns 0, or -1 with `patches` and `list` untouched when memory ran out.
 */
static inline int lv2_patch_order(const char *plugin_uri, struct lv2_patch *patches, uint32_t n, uint32_t *list)
{
    const int pianoteq = plugin_uri && strncmp(plugin_uri, LV2_ORDER_PIANOTEQ_PREFIX, sizeof(LV2_ORDER_PIANOTEQ_PREFIX) - 1) == 0;
    struct lv2_order_key *keys = calloc(n ? n : 1u, sizeof(*keys));
    char **pages = calloc(n ? n : 1u, sizeof(*pages));
    uint32_t i;

    if (!keys || !pages)
    {
        free(keys);
        free(pages);
        return -1;
    }
    for (i = 0; i < n; i++)
    {
        const int row = pianoteq ? lv2_order_row_of(patches[i].uri) : -1;

        if (row >= 0)
        {
            pages[i] = strdup(LV2_ORDER_PIANOTEQ_ROWS[row].page);
            if (!pages[i])
            {
                for (i = 0; i < n; i++)
                    free(pages[i]);
                free(keys);
                free(pages);
                return -1;
            }
            keys[i].a = row;
        }
        else if (pianoteq)
        {
            keys[i].tier = 1;
            keys[i].a = (int64_t)lv2_order_group_rank(patches[i].group_symbol);
        }
        else
            keys[i].a = -((int64_t)patches[i].gprio * 1000000 + patches[i].prio);
    }
    for (i = 0; i < n; i++)
        list[i] = i;
    {
        struct lv2_order_ctx ctx = { patches, keys };

        qsort_r(list, n, sizeof(*list), lv2_order_cmp, &ctx);
    }
    for (i = 0; i < n; i++)
        if (pages[i])
        {
            free(patches[i].group);
            patches[i].group = pages[i];
        }
    free(keys);
    free(pages);
    return 0;
}

#endif
