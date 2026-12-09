#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# What the three loggers of tests/fake_event_log.clap were handed, against the nine packets tests/ump_seq_send and
# tests/jack_ump_probe play (plugin-hostd#363), value for value, and each event's frame against the packet's own:
#
#   ump_log_check.py <log dir> <slack> <offsets> <note_drops 0> <note_drops 1> <note_drops 2>
#
# <offsets>: nine frames, comma-separated, each packet's frame after the first one's as the source played them; an event
# may land <slack> frames from it. <note_drops N>: the instance's note_drops reply, whose last word is its unmappable count;
# "-" skips that check (a caller that cannot ask the worker: plugin-hostd relays no note_drops).
# The packets, all MIDI 2.0 channel voice, group 0, channel 1: note on 60 (velocity 0xabcd), note on 64 (0x0123),
# per-note pitch bend 64 (0xc0000000), poly pressure 60 (0x12345678), per-note #74 on 64 (0x12345679), controller 7
# (0x87654321), channel pitch bend (0x80000001), note off 60 (0x8000), note off 64 (1).
import sys

logdir, slack, offsets = sys.argv[1], int(sys.argv[2]), [int(x) for x in sys.argv[3].split(",")]
drops = sys.argv[4:7]
# clap/events.h: the note expressions
VOLUME, PAN, TUNING, VIBRATO, EXPRESSION, BRIGHTNESS, PRESSURE = range(7)
fails = 0


def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def read(word):
    try:
        return [line.split() for line in open(f"{logdir}/{word}.log")]
    except OSError as e:
        check(False, f"{word}: no log ({e})")
        return []


def kv(line):
    return {k: v for k, v in (w.split("=", 1) for w in line if "=" in w)}


def dropped(n, want, what):
    if drops[n] == "-":
        print(f"skip {what}: no note_drops")
        return
    check(drops[n].split()[-1:] == [want], f"{what} ({drops[n]})")


def frames(label, lines, packets):
    """each logged event's frame after the first, against the packet it came from"""
    if len(lines) != len(packets):
        return
    f = [int(line[1]) for line in lines]
    for line, k, frame in zip(lines, packets, f):
        want = offsets[k] - offsets[packets[0]]
        check(abs(frame - f[0] - want) <= slack,
              f"{label}: packet {k} ({line[0]}) at frame {frame - f[0]} after the first, played at {want} (slack {slack})")


# the CLAP dialect: notes with their 16-bit velocity, per-note expressions on the right id
L = read("event-log")
check([x[0] for x in L] == ["on", "on", "expr", "expr", "expr", "expr", "off", "off"],
      f"CLAP: two notes, four expressions, two note offs, in order ({[x[0] for x in L]})")
if len(L) == 8:
    on60, on64, bend, press, bright, chbend, off60, off64 = [kv(x) for x in L]
    A, B = on60["id"], on64["id"]
    check(on60["key"] == "60" and float(on60["v"]) == 0xabcd / 65535,
          f"CLAP: note on key 60 velocity {on60['v']} = 0xabcd / 65535, not the 7-bit {(0xabcd >> 9) / 127}")
    check(on64["key"] == "64" and float(on64["v"]) == 0x0123 / 65535 and A != B,
          f"CLAP: note on key 64 velocity {on64['v']} = 0x0123 / 65535 (7 bits would be 0), its own id {B}")
    check(bend["x"] == str(TUNING) and bend["id"] == B and bend["key"] == "64" and float(bend["v"]) == 24.0,
          f"CLAP: the per-note pitch bend of key 64 is TUNING +24 on its note id {B} (x={bend['x']} id={bend['id']} v={bend['v']})")
    check(press["x"] == str(PRESSURE) and press["id"] == A and round(float(press["v"]) * 4294967295) == 0x12345678,
          f"CLAP: poly pressure 0x12345678 is PRESSURE of id {A}, all 32 bits ({press['v']})")
    check(bright["x"] == str(BRIGHTNESS) and bright["id"] == B and round(float(bright["v"]) * 4294967295) == 0x12345679,
          f"CLAP: per-note controller #74 = 0x12345679 is BRIGHTNESS of id {B}, all 32 bits ({bright['v']})")
    check(chbend["x"] == str(TUNING) and chbend["id"] == "-1" and chbend["key"] == "-1" and float(chbend["v"]) == 2.0 / 2147483648.0,
          f"CLAP: channel bend one LSB above the centre is a channel TUNING of {chbend['v']}, not 0")
    check(off60["id"] == A and float(off60["v"]) == 0x8000 / 65535 and off64["id"] == B and float(off64["v"]) == 1 / 65535,
          "CLAP: each note off carries its note on's id and its 16-bit velocity")
frames("CLAP", L, [0, 1, 2, 3, 4, 6, 7, 8])
dropped(0, "1", "CLAP: controller 7 has no CLAP expression and is counted unmappable")

# plain MIDI: the standard downgrade
L = read("event-log-midi")
got = [" ".join(x[2:]) for x in L]
want = ["90 3c 55", "90 40 01", "a0 3c 09", "b0 07 43", "e0 00 40", "80 3c 40", "80 40 00"]
check(got == want, f"MIDI: the downgrade, velocity 16->7 bits (0x0123 sent as 1), pressure and controller 32->7, bend 32->14 ({got})")
frames("MIDI", L, [0, 1, 3, 5, 6, 7, 8])
dropped(1, "2", "MIDI: the per-note bend and #74 have no MIDI 1.0 form and are counted")

# MIDI 2.0: every packet word for word
L = read("event-log-midi2")
got = [" ".join(x[2:4]) for x in L]
want = ["40903c00 abcd0000", "40904000 01230000", "40604000 c0000000", "40a03c00 12345678", "4000404a 12345679",
        "40b00700 87654321", "40e00000 80000001", "40803c00 80000000", "40804000 00010000"]
check(got == want and all(x[4:6] == ["00000000", "00000000"] for x in L), f"MIDI2: the nine packets unchanged ({got})")
frames("MIDI2", L, list(range(9)))
dropped(2, "0", "MIDI2: nothing counted")
sys.exit(1 if fails else 0)
