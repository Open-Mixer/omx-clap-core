/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */
/*
 * A virtual MIDI 2.0 device for tests/jack_ump_alsa_e2e.sh (plugin-hostd#363): an ALSA sequencer client in UMP MIDI 2.0
 * mode whose one port is connected to each port named on the command line (client:port, as note_input answers it
 * after "alsa-seq:"), and which plays the fixed sequence below through a queue of its own, each packet at its time
 * after the start, then waits for the queue to have sent them all. The times are what the test reads back as frames.
 *
 *   ump_seq_send <client:port> [<client:port> ...]
 *
 * Every packet is UMP message type 4 (MIDI 2.0 channel voice), group 0, channel 1 (index 0).
 */
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define UMP4(st, ch, idx, lo) (0x40000000u | (uint32_t)(st) << 20 | (uint32_t)(ch) << 16 | (uint32_t)(idx) << 8 | (uint32_t)(lo))

static const struct
{
    unsigned ms;
    uint32_t w0, w1;
} g_sequence[] = {
    {  0, UMP4(0x9, 0, 60, 0), 0xabcd0000u },     // note on, key 60, velocity 0xabcd
    {  0, UMP4(0x9, 0, 64, 0), 0x01230000u },     // note on, key 64, velocity 0x0123 (7 bits: 0)
    { 10, UMP4(0x6, 0, 64, 0), 0xc0000000u },     // per-note pitch bend, key 64: +half scale
    { 12, UMP4(0xa, 0, 60, 0), 0x12345678u },     // poly pressure, key 60
    { 14, UMP4(0x0, 0, 64, 74), 0x12345679u },    // registered per-note controller #74 (brightness), key 64
    { 16, UMP4(0xb, 0, 7, 0), 0x87654321u },      // controller 7, channel volume
    { 18, UMP4(0xe, 0, 0, 0), 0x80000001u },      // channel pitch bend, one LSB above the centre
    { 30, UMP4(0x8, 0, 60, 0), 0x80000000u },     // note off, key 60, velocity 0x8000
    { 30, UMP4(0x8, 0, 64, 0), 0x00010000u },     // note off, key 64, velocity 1
};
#define SEQUENCE (sizeof(g_sequence) / sizeof(g_sequence[0]))

int main(int argc, char **argv)
{
    snd_seq_t *seq;
    int port, queue, i;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s <client:port> ...\n", argv[0]);
        return 2;
    }
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, 0) < 0)
    {
        fprintf(stderr, "ump_seq_send: no ALSA sequencer\n");
        return 1;
    }
    if (snd_seq_set_client_midi_version(seq, SND_SEQ_CLIENT_UMP_MIDI_2_0) < 0)
    {
        fprintf(stderr, "ump_seq_send: the sequencer refuses a UMP client\n");
        return 1;
    }
    snd_seq_set_client_name(seq, "omx-ump-test-device");
    port = snd_seq_create_simple_port(seq, "out", SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                      SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    queue = snd_seq_alloc_queue(seq);
    if (port < 0 || queue < 0)
    {
        fprintf(stderr, "ump_seq_send: no port or queue\n");
        return 1;
    }
    for (i = 1; i < argc; i++)
    {
        snd_seq_addr_t dest;

        if (snd_seq_parse_address(seq, &dest, argv[i]) < 0 || snd_seq_connect_to(seq, port, dest.client, dest.port) < 0)
        {
            fprintf(stderr, "ump_seq_send: cannot connect to %s\n", argv[i]);
            return 1;
        }
    }
    snd_seq_start_queue(seq, queue, NULL);
    snd_seq_drain_output(seq);
    for (i = 0; i < (int)SEQUENCE; i++)
    {
        snd_seq_ump_event_t ev;
        snd_seq_real_time_t at = { g_sequence[i].ms / 1000u, (g_sequence[i].ms % 1000u) * 1000000u };
        uint32_t words[2] = { g_sequence[i].w0, g_sequence[i].w1 };

        // 50 ms ahead of the first, so every packet is scheduled before the queue reaches it
        at.tv_nsec += 50000000u;
        memset(&ev, 0, sizeof(ev));
        snd_seq_ev_set_source(&ev, port);
        snd_seq_ev_set_subs(&ev);
        snd_seq_ev_schedule_real(&ev, queue, 0, &at);
        snd_seq_ev_set_ump_data(&ev, words, sizeof(words));
        if (snd_seq_ump_event_output(seq, &ev) < 0)
        {
            fprintf(stderr, "ump_seq_send: packet %d refused\n", i);
            return 1;
        }
    }
    snd_seq_drain_output(seq);
    snd_seq_sync_output_queue(seq);
    {
        // the queue has sent the last packet once its time is past: 50 ms ahead, 30 ms of sequence, and a margin
        struct timespec wait = { 0, 200000000 };
        nanosleep(&wait, NULL);
    }
    snd_seq_close(seq);
    return 0;
}
