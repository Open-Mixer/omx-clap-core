#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# The MIDI 2.0 input from the ALSA sequencer, end to end (plugin-hostd#363): jackd with the dummy driver under a server
# name of its own, omx-clap-host started with OMX_CLAP_UMP_INPUT=alsa (the environment plugin-hostd's workers inherit),
# three instances of tests/fake_event_log.clap (the CLAP, MIDI and MIDI 2.0 dialects), each read from its own port on
# the host's sequencer client as note_input names it, and tests/ump_seq_send, a virtual UMP MIDI 2.0 device, playing a
# fixed sequence into all three through a queue of its own. Each plugin writes what it was handed when it is removed;
# every event is checked value for value, and its frame against the time the device scheduled it at.
#
# Needs /dev/snd/seq on a kernel whose sequencer takes UMP clients (6.5 or later, CONFIG_SND_SEQ_UMP), jackd (jack2)
# and a host built with alsa-lib. The sequencer is the machine's: the device and the host's client are seen there while
# the test runs, and connect to nothing else.
#
# OMX_CLAP_HOST:    the binary (default ./omx-clap-host)
# JACK2_LIBDIR:     a directory put first on LD_LIBRARY_PATH holding links to jack2's libjack.so.0 and libjackserver.so.0
#                   alone, on a machine whose default ones are PipeWire's (Fedora with pipewire-jack-audio-connection-kit-libs);
#                   never /usr/lib64 itself, which puts every installed library before the host's own
# UMP_E2E_PORT:     the socket port (default 5571)
# UMP_E2E_SLACK:    the frames a packet may land from its scheduled time (default 8, a sixth of a millisecond at 48 kHz)

set -u

here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib/protocol_client.sh"
root=$(dirname "$here")
host=${OMX_CLAP_HOST:-$root/omx-clap-host}
port=${UMP_E2E_PORT:-5571}
slack=${UMP_E2E_SLACK:-8}
fixture=$here/fake_event_log.clap
sender=$here/ump_seq_send

for f in "$host" "$fixture" "$sender"; do
    [ -e "$f" ] || { echo "missing $f" >&2; exit 2; }
done
[ -c /dev/snd/seq ] || { echo "NOT RUN: no /dev/snd/seq" >&2; exit 2; }
command -v jackd >/dev/null || { echo "NOT RUN: no jackd (jack2)" >&2; exit 2; }

failures=0
step() {
    if [ "$1" -eq 0 ]; then
        echo "ok   $2"
    else
        echo "FAIL $2"
        failures=$((failures + 1))
        tail -5 "$runtime/host.log" 2>/dev/null | sed 's/^/     host: /'
    fi
}

runtime=$(mktemp -d /tmp/omx-ump-e2e.XXXXXX)
server=omx-ump-e2e-$$
jpid=
hpid=
cleanup() {
    [ -n "$hpid" ] && kill "$hpid" 2>/dev/null && wait "$hpid" 2>/dev/null
    [ -n "$jpid" ] && kill "$jpid" 2>/dev/null && wait "$jpid" 2>/dev/null
    rm -rf "$runtime"
}
trap cleanup EXIT
export JACK_DEFAULT_SERVER=$server JACK_NO_AUDIO_RESERVATION=1
[ -n "${JACK2_LIBDIR:-}" ] && export LD_LIBRARY_PATH=$JACK2_LIBDIR${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
mkdir -p "$runtime/log"

# a mode that is not one is refused at start, from the option and from the environment alike
OMX_CLAP_UMP_INPUT=alsa timeout 5 "$host" -n -p $((port + 1)) --ump-input=bogus >"$runtime/bad1.log" 2>&1
r1=$?
OMX_CLAP_UMP_INPUT=bogus timeout 5 "$host" -n -p $((port + 1)) >"$runtime/bad2.log" 2>&1
r2=$?
[ $r1 -ne 0 ] && [ $r1 -ne 124 ] && grep -q 'off, alsa or jack' "$runtime/bad1.log" && [ $r2 -ne 0 ] && [ $r2 -ne 124 ] && grep -q 'off, alsa or jack' "$runtime/bad2.log"
step $? "--ump-input=bogus and OMX_CLAP_UMP_INPUT=bogus are refused at start ($r1, $r2)"

jackd -r -n "$server" -d dummy -r 48000 -p 256 >"$runtime/jackd.log" 2>&1 &
jpid=$!
FAKE_EVENT_LOG=$runtime/log OMX_CLAP_UMP_INPUT=alsa "$host" -n -p "$port" >"$runtime/host.log" 2>&1 &
hpid=$!
protocol_wait_ready "$runtime/host.log" || { echo "FAIL the host never said it was ready"; cat "$runtime/host.log"; exit 1; }
exec 3<>/dev/tcp/127.0.0.1/"$port"

# jackd may still be starting: the first add is asked again until it answers
reply=
for _ in $(seq 50); do
    reply=$(send "add clap:$fixture#org.omx-clap-host.test.event-log 0")
    [ "$reply" = "resp 0" ] && break
    sleep 0.1
done
[ "$reply" = "resp 0" ]; step $? "add the CLAP-dialect logger as 0 ($reply)"
reply=$(send "add clap:$fixture#org.omx-clap-host.test.event-log-midi 1"); [ "$reply" = "resp 1" ]; step $? "add the MIDI-dialect logger as 1 ($reply)"
reply=$(send "add clap:$fixture#org.omx-clap-host.test.event-log-midi2 2"); [ "$reply" = "resp 2" ]; step $? "add the MIDI 2.0-dialect logger as 2 ($reply)"

addr=()
for n in 0 1 2; do
    reply=$(send "note_input $n")
    case $reply in
        "resp 0 alsa-seq:"[0-9]*:[0-9]*) addr[n]=${reply#resp 0 alsa-seq:}; step 0 "note_input $n names its sequencer port, not midi_in ($reply)" ;;
        *) step 1 "note_input $n names its sequencer port, not midi_in ($reply)" ;;
    esac
done
[ "${#addr[@]}" -eq 3 ] || { echo "FAIL no sequencer ports to play into"; exit 1; }
aconnect -l 2>/dev/null | grep -q "effect_0" ; step $? "the host's sequencer client lists effect_0's port"
# one place only: the instance's JACK client has its audio ports and no midi_in, so a device linked to midi_in cannot
# play it a second time (libjack asked through ctypes: no tool of jack's needed)
python3 -I - <<'PY'
import ctypes, sys
jack = ctypes.CDLL("libjack.so.0")
jack.jack_client_open.restype = ctypes.c_void_p
jack.jack_client_close.argtypes = [ctypes.c_void_p]
status = ctypes.c_int(0)
c = jack.jack_client_open(b"ump-e2e-graph", 1, ctypes.byref(status))  # JackNoStartServer
if not c:
    print("FAIL no JACK client to read the graph"); sys.exit(1)
jack.jack_get_ports.restype = ctypes.POINTER(ctypes.c_char_p)
jack.jack_get_ports.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_ulong]
names, got = [], jack.jack_get_ports(c, b"^effect_0:", None, 0)
while got and got[len(names)]:
    names.append(got[len(names)].decode())
jack.jack_client_close(c)
print("     effect_0's ports:", " ".join(names))
sys.exit(0 if names and "effect_0:midi_in" not in names else 1)
PY
step $? "effect_0 is in the JACK graph without a midi_in: its notes are read from the sequencer only"

timeout 10 "$sender" "${addr[0]}" "${addr[1]}" "${addr[2]}"; step $? "the virtual UMP device played its sequence into the three ports"
sleep 0.3

drops=()
for n in 0 1 2; do drops[n]=$(send "note_drops $n"); done
for n in 0 1 2; do reply=$(send "remove $n"); [ "$reply" = "resp 0" ]; step $? "remove $n writes its log ($reply)"; done

# the device's schedule, in ms after its first packet, as frames at the server's 48 kHz
python3 -I "$here/ump_log_check.py" "$runtime/log" "$slack" 0,0,480,576,672,768,864,1440,1440 "${drops[0]}" "${drops[1]}" "${drops[2]}"
step $? "what each plugin was handed, value for value and frame for frame"

# a chain (#300): a member hears what its head hears, as with JACK MIDI it hears the head's midi_in, and never its own
# sequencer port while it is a member. The MIDI 2.0 logger heads (3), the CLAP logger is its layer (4); the sequence is
# played into both ports, so a layer that read its own port as well would log every event twice
mkdir -p "$runtime/log1" && mv "$runtime/log"/*.log "$runtime/log1/"
reply=$(send "add clap:$fixture#org.omx-clap-host.test.event-log-midi2 3"); [ "$reply" = "resp 3" ]; step $? "add the MIDI 2.0-dialect logger as 3 ($reply)"
reply=$(send "add clap:$fixture#org.omx-clap-host.test.event-log 4"); [ "$reply" = "resp 4" ]; step $? "add the CLAP-dialect logger as 4 ($reply)"
reply=$(send "chain 1 3 4"); [ "$reply" = "resp 0" ]; step $? "chain 1 3 4: the CLAP logger is the MIDI 2.0 logger's layer ($reply)"
chain_addr=()
for n in 3 4; do
    reply=$(send "note_input $n")
    case $reply in "resp 0 alsa-seq:"[0-9]*:[0-9]*) chain_addr+=("${reply#resp 0 alsa-seq:}") ;; esac
done
[ "${#chain_addr[@]}" -eq 2 ]; step $? "the head and its layer each name a sequencer port (${chain_addr[*]})"
timeout 10 "$sender" "${chain_addr[@]}"; step $? "the virtual UMP device played its sequence into the head's port and the layer's"
sleep 0.3
drops_layer=$(send "note_drops 4")
for n in 4 3; do reply=$(send "remove $n"); [ "$reply" = "resp 0" ]; step $? "remove $n writes its log ($reply)"; done
# the MIDI-dialect logger played no part in the chain: its first log stands in, so the one check reads all three
cp "$runtime/log1/event-log-midi.log" "$runtime/log/"
python3 -I "$here/ump_log_check.py" "$runtime/log" "$slack" 0,0,480,576,672,768,864,1440,1440 "$drops_layer" "${drops[1]}" -
step $? "the layer was handed what its head heard, once, value for value and frame for frame"

[ "$failures" -eq 0 ] && echo "jack_ump_alsa_e2e: all passed" || echo "jack_ump_alsa_e2e: $failures failure(s)"
[ "$failures" -eq 0 ]
