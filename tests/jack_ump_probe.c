/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */
/*
 * A MIDI 2.0 source on PipeWire's JACK for tests/jack_ump_pw_e2e.sh (plugin-hostd#363): a client with one output port
 * of PipeWire's raw UMP type ("32 bit raw UMP"), connected to each input port named on the command line, prints each
 * one's type and the period, then in one cycle writes the sequence below at its frames and, in the next, the two note
 * offs: the packets of tests/ump_seq_send, in the same order. Exits 0
 * once both cycles were written, 1 when the server makes no port of that type or a connection is refused.
 *
 *   jack_ump_probe <client:port> [<client:port> ...]
 */
#include <jack/jack.h>
#include <jack/midiport.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define UMP_TYPE "32 bit raw UMP"
#define UMP4(st, ch, idx, lo) (0x40000000u | (uint32_t)(st) << 20 | (uint32_t)(ch) << 16 | (uint32_t)(idx) << 8 | (uint32_t)(lo))

static const struct
{
    uint32_t cycle, frame, w0, w1;
} g_sequence[] = {
    { 0, 10, UMP4(0x9, 0, 60, 0), 0xabcd0000u },      // note on, key 60, velocity 0xabcd
    { 0, 20, UMP4(0x9, 0, 64, 0), 0x01230000u },      // note on, key 64, velocity 0x0123
    { 0, 100, UMP4(0x6, 0, 64, 0), 0xc0000000u },     // per-note pitch bend, key 64: +half scale
    { 0, 110, UMP4(0xa, 0, 60, 0), 0x12345678u },     // poly pressure, key 60
    { 0, 120, UMP4(0x0, 0, 64, 74), 0x12345679u },    // registered per-note #74, key 64
    { 0, 130, UMP4(0xb, 0, 7, 0), 0x87654321u },      // controller 7
    { 0, 140, UMP4(0xe, 0, 0, 0), 0x80000001u },      // channel pitch bend, one LSB above the centre
    { 1, 5, UMP4(0x8, 0, 60, 0), 0x80000000u },       // note off, key 60
    { 1, 6, UMP4(0x8, 0, 64, 0), 0x00010000u },       // note off, key 64
};
#define SEQUENCE (sizeof(g_sequence) / sizeof(g_sequence[0]))

static jack_port_t *g_out;
static atomic_int g_armed, g_cycle;

static int process(jack_nframes_t nframes, void *arg)
{
    void *buf = jack_port_get_buffer(g_out, nframes);
    int cycle;

    (void)arg;
    jack_midi_clear_buffer(buf);
    if (!atomic_load(&g_armed) || (cycle = atomic_load(&g_cycle)) > 1)
        return 0;
    for (size_t i = 0; i < SEQUENCE; i++)
        if ((int)g_sequence[i].cycle == cycle && g_sequence[i].frame < nframes)
        {
            const uint32_t words[2] = { g_sequence[i].w0, g_sequence[i].w1 };

            jack_midi_event_write(buf, g_sequence[i].frame, (const jack_midi_data_t *)words, sizeof(words));
        }
    atomic_store(&g_cycle, cycle + 1);
    return 0;
}

int main(int argc, char **argv)
{
    jack_client_t *c = jack_client_open("ump-probe", JackNoStartServer, NULL);
    struct timespec tick = { 0, 20000000 };

    if (!c)
    {
        fprintf(stderr, "jack_ump_probe: no JACK server\n");
        return 1;
    }
    if (!(g_out = jack_port_register(c, "ump_out", UMP_TYPE, JackPortIsOutput, 0)))
    {
        fprintf(stderr, "jack_ump_probe: the server makes no \"%s\" port\n", UMP_TYPE);
        return 1;
    }
    jack_set_process_callback(c, process, NULL);
    if (jack_activate(c))
        return 1;
    for (int i = 1; i < argc; i++)
    {
        jack_port_t *in = jack_port_by_name(c, argv[i]);

        printf("%s %s\n", argv[i], in ? jack_port_type(in) : "(none)");
        if (jack_connect(c, jack_port_name(g_out), argv[i]))
        {
            fprintf(stderr, "jack_ump_probe: cannot connect to %s\n", argv[i]);
            return 1;
        }
    }
    // a few cycles for the links to carry, then the sequence
    for (int i = 0; i < 10; i++)
        nanosleep(&tick, NULL);
    atomic_store(&g_armed, 1);
    for (int i = 0; i < 200 && atomic_load(&g_cycle) < 2; i++)
        nanosleep(&tick, NULL);
    for (int i = 0; i < 10; i++)
        nanosleep(&tick, NULL);
    printf("period %u\n", jack_get_buffer_size(c));
    jack_client_close(c);
    return atomic_load(&g_cycle) >= 2 ? 0 : 1;
}
