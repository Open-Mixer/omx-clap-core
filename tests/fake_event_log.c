/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */
/*
 * A plugin for the tests that keeps every event of its note input, exactly, and writes them out when it is destroyed:
 * what a host handed a plugin across the process boundary of omx-clap-host, read back value for value (plugin-hostd#363).
 * fake_synth's readback (fake_synth_poly_stats) is a function of the loaded file, which only a test that loads the
 * plugin in its own process can call; a worker's plugin is in the worker.
 *   org.omx-clap-host.test.event-log         stereo out (silence), one note input of the CLAP dialect only
 *   org.omx-clap-host.test.event-log-midi    the same, the MIDI dialect only
 *   org.omx-clap-host.test.event-log-midi2   the same, the MIDI 2.0 dialect only
 * $FAKE_EVENT_LOG names a directory; at destroy the plugin writes <dir>/<the id's last word>.log, one line per event in
 * the order it came, its frame the block's steady time plus the event's time:
 *   on|off <frame> id=<note id> ch=<channel> key=<key> v=<velocity %.17g>
 *   expr <frame> x=<expression id> id=<note id> ch=<channel> key=<key> v=<value %.17g>
 *   midi <frame> <b0> <b1> <b2>               (hex)
 *   midi2 <frame> <w0> <w1> <w2> <w3>         (hex)
 *   other <frame> type=<type>
 * Keeping an event is a store into an array sized at init; nothing is allocated or written to a file in process().
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <clap/clap.h>

#define LOG_EVENTS 4096u

typedef struct {
    const char *id;
    const char *word;
    uint32_t dialect;
} variant_t;

static const variant_t g_variants[] = {
    { "org.omx-clap-host.test.event-log", "event-log", CLAP_NOTE_DIALECT_CLAP },
    { "org.omx-clap-host.test.event-log-midi", "event-log-midi", CLAP_NOTE_DIALECT_MIDI },
    { "org.omx-clap-host.test.event-log-midi2", "event-log-midi2", CLAP_NOTE_DIALECT_MIDI2 },
};
#define VARIANTS (sizeof(g_variants) / sizeof(g_variants[0]))

typedef struct {
    int64_t frame;
    uint16_t type;
    union {
        clap_event_note_t note;
        clap_event_note_expression_t expr;
        clap_event_midi_t midi;
        clap_event_midi2_t midi2;
    } e;
} kept_t;

typedef struct {
    clap_plugin_t plugin;
    const variant_t *variant;
    kept_t *kept;
    uint32_t n_kept, lost;
} log_plugin_t;

static const char *const g_features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, NULL };
static clap_plugin_descriptor_t g_desc[VARIANTS];

static uint32_t audio_ports_count(const clap_plugin_t *plugin, bool is_input)
{
    (void)plugin;
    return is_input ? 0 : 1;
}

static bool audio_ports_get(const clap_plugin_t *plugin, uint32_t index, bool is_input, clap_audio_port_info_t *info)
{
    (void)plugin;
    if (is_input || index)
        return false;
    memset(info, 0, sizeof(*info));
    info->id = 0;
    snprintf(info->name, sizeof(info->name), "out");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}

static const clap_plugin_audio_ports_t g_audio_ports = { audio_ports_count, audio_ports_get };

static uint32_t note_ports_count(const clap_plugin_t *plugin, bool is_input)
{
    (void)plugin;
    return is_input ? 1 : 0;
}

static bool note_ports_get(const clap_plugin_t *plugin, uint32_t index, bool is_input, clap_note_port_info_t *info)
{
    const log_plugin_t *p = plugin->plugin_data;

    if (!is_input || index)
        return false;
    memset(info, 0, sizeof(*info));
    info->id = 0;
    info->supported_dialects = p->variant->dialect;
    info->preferred_dialect = p->variant->dialect;
    snprintf(info->name, sizeof(info->name), "notes");
    return true;
}

static const clap_plugin_note_ports_t g_note_ports = { note_ports_count, note_ports_get };

static bool plugin_init(const clap_plugin_t *plugin)
{
    log_plugin_t *p = plugin->plugin_data;

    p->kept = calloc(LOG_EVENTS, sizeof(kept_t));
    return p->kept != NULL;
}

static void plugin_destroy(const clap_plugin_t *plugin)
{
    log_plugin_t *p = plugin->plugin_data;
    const char *dir = getenv("FAKE_EVENT_LOG");

    if (dir && *dir && p->kept)
    {
        char path[4096];
        FILE *f;

        snprintf(path, sizeof(path), "%s/%s.log", dir, p->variant->word);
        if ((f = fopen(path, "w")) != NULL)
        {
            for (uint32_t i = 0; i < p->n_kept; i++)
            {
                const kept_t *k = &p->kept[i];

                switch (k->type)
                {
                case CLAP_EVENT_NOTE_ON:
                case CLAP_EVENT_NOTE_OFF:
                    fprintf(f, "%s %lld id=%d ch=%d key=%d v=%.17g\n", k->type == CLAP_EVENT_NOTE_ON ? "on" : "off", (long long)k->frame,
                            k->e.note.note_id, k->e.note.channel, k->e.note.key, k->e.note.velocity);
                    break;
                case CLAP_EVENT_NOTE_EXPRESSION:
                    fprintf(f, "expr %lld x=%d id=%d ch=%d key=%d v=%.17g\n", (long long)k->frame, k->e.expr.expression_id,
                            k->e.expr.note_id, k->e.expr.channel, k->e.expr.key, k->e.expr.value);
                    break;
                case CLAP_EVENT_MIDI:
                    fprintf(f, "midi %lld %02x %02x %02x\n", (long long)k->frame, k->e.midi.data[0], k->e.midi.data[1], k->e.midi.data[2]);
                    break;
                case CLAP_EVENT_MIDI2:
                    fprintf(f, "midi2 %lld %08x %08x %08x %08x\n", (long long)k->frame, k->e.midi2.data[0], k->e.midi2.data[1],
                            k->e.midi2.data[2], k->e.midi2.data[3]);
                    break;
                default:
                    fprintf(f, "other %lld type=%u\n", (long long)k->frame, k->type);
                    break;
                }
            }
            if (p->lost)
                fprintf(f, "lost %u\n", p->lost);
            fclose(f);
        }
    }
    free(p->kept);
    free(p);
}

static bool plugin_activate(const clap_plugin_t *plugin, double rate, uint32_t min, uint32_t max)
{
    (void)plugin, (void)rate, (void)min, (void)max;
    return true;
}

static void plugin_deactivate(const clap_plugin_t *plugin)
{
    (void)plugin;
}

static bool plugin_start(const clap_plugin_t *plugin)
{
    (void)plugin;
    return true;
}

static void plugin_stop(const clap_plugin_t *plugin)
{
    (void)plugin;
}

static void plugin_reset(const clap_plugin_t *plugin)
{
    (void)plugin;
}

static clap_process_status plugin_process(const clap_plugin_t *plugin, const clap_process_t *process)
{
    log_plugin_t *p = plugin->plugin_data;
    const uint32_t count = process->in_events->size(process->in_events);

    for (uint32_t i = 0; i < count; i++)
    {
        const clap_event_header_t *h = process->in_events->get(process->in_events, i);
        kept_t *k;
        size_t size;

        if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type == CLAP_EVENT_PARAM_VALUE || h->type == CLAP_EVENT_TRANSPORT)
            continue;
        if (p->n_kept >= LOG_EVENTS)
        {
            p->lost++;
            continue;
        }
        k = &p->kept[p->n_kept++];
        k->frame = process->steady_time + (int64_t)h->time;
        k->type = h->type;
        size = h->size < sizeof(k->e) ? h->size : sizeof(k->e);
        memcpy(&k->e, h, size);
    }
    for (uint32_t c = 0; c < process->audio_outputs[0].channel_count; c++)
        memset(process->audio_outputs[0].data32[c], 0, sizeof(float) * process->frames_count);
    return CLAP_PROCESS_CONTINUE;
}

static const void *plugin_get_extension(const clap_plugin_t *plugin, const char *id)
{
    (void)plugin;
    if (!strcmp(id, CLAP_EXT_AUDIO_PORTS))
        return &g_audio_ports;
    if (!strcmp(id, CLAP_EXT_NOTE_PORTS))
        return &g_note_ports;
    return NULL;
}

static void plugin_on_main_thread(const clap_plugin_t *plugin)
{
    (void)plugin;
}

static uint32_t factory_count(const clap_plugin_factory_t *factory)
{
    (void)factory;
    return VARIANTS;
}

static const clap_plugin_descriptor_t *factory_descriptor(const clap_plugin_factory_t *factory, uint32_t index)
{
    (void)factory;
    if (index >= VARIANTS)
        return NULL;
    g_desc[index] = (clap_plugin_descriptor_t){ .clap_version = CLAP_VERSION_INIT, .id = g_variants[index].id,
                                                .name = g_variants[index].word, .vendor = "omx-clap-host tests",
                                                .version = "1.0.0", .features = g_features };
    return &g_desc[index];
}

static const clap_plugin_t *factory_create(const clap_plugin_factory_t *factory, const clap_host_t *host, const char *id)
{
    (void)host;
    for (uint32_t i = 0; i < VARIANTS; i++)
    {
        log_plugin_t *p;

        if (strcmp(id, g_variants[i].id))
            continue;
        if (!(p = calloc(1, sizeof(*p))))
            return NULL;
        p->variant = &g_variants[i];
        p->plugin.desc = factory_descriptor(factory, i);
        p->plugin.plugin_data = p;
        p->plugin.init = plugin_init;
        p->plugin.destroy = plugin_destroy;
        p->plugin.activate = plugin_activate;
        p->plugin.deactivate = plugin_deactivate;
        p->plugin.start_processing = plugin_start;
        p->plugin.stop_processing = plugin_stop;
        p->plugin.reset = plugin_reset;
        p->plugin.process = plugin_process;
        p->plugin.get_extension = plugin_get_extension;
        p->plugin.on_main_thread = plugin_on_main_thread;
        return &p->plugin;
    }
    return NULL;
}

static const clap_plugin_factory_t g_factory = { factory_count, factory_descriptor, factory_create };

static bool entry_init(const char *path)
{
    (void)path;
    return true;
}

static void entry_deinit(void)
{
}

static const void *entry_get_factory(const char *id)
{
    return strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? NULL : &g_factory;
}

CLAP_EXPORT const clap_plugin_entry_t clap_entry = { CLAP_VERSION_INIT, entry_init, entry_deinit, entry_get_factory };
