#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# The MIDI 2.0 input from PipeWire's JACK raw UMP port, end to end (plugin-hostd#363): a PipeWire of its own on a private
# runtime dir (no session manager), omx-clap-host started with OMX_CLAP_UMP_INPUT=jack, three instances of
# tests/fake_event_log.clap (the CLAP, MIDI and MIDI 2.0 dialects) whose midi_in is of the type "32 bit raw UMP", and
# tests/jack_ump_probe writing the nine packets tests/ump_seq_send plays into all three at frames of its cycles. Each
# plugin writes what it was handed when it is removed; every event is checked value for value and frame for frame,
# which on a JACK port is exact: slack 0. The PipeWire of the session that runs it is never touched.
#
# OMX_CLAP_HOST:    the binary (default ./omx-clap-host), linked to PipeWire's libjack
# UMP_E2E_PORT:     the socket port (default 5573)

set -u

here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib/protocol_client.sh"
root=$(dirname "$here")
host=${OMX_CLAP_HOST:-$root/omx-clap-host}
port=${UMP_E2E_PORT:-5573}
fixture=$here/fake_event_log.clap
probe=$here/jack_ump_probe

for f in "$host" "$fixture" "$probe"; do
    [ -e "$f" ] || { echo "missing $f" >&2; exit 2; }
done
command -v pipewire >/dev/null || { echo "NOT RUN: no pipewire" >&2; exit 2; }
# a private user, net, pid and mount namespace when the machine gives one, as the other jack e2e tests run (CI does);
# where it does not (a rootless container), the private runtime dir alone keeps the session's PipeWire out of it
if [ -z "${UMP_E2E_INSIDE:-}" ] && unshare --user --map-root-user --net --pid --fork --mount-proc true 2>/dev/null; then
    UMP_E2E_INSIDE=1 OMX_CLAP_HOST=$host UMP_E2E_PORT=$port exec unshare --user --map-root-user --net --pid --fork --mount-proc "$0" "$@"
fi
[ -n "${UMP_E2E_INSIDE:-}" ] && ip link set lo up 2>/dev/null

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

runtime=$(mktemp -d /tmp/omx-ump-pw-e2e.XXXXXX)
pids=()
cleanup() {
    exec 3>&- 2>/dev/null
    for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done
    wait 2>/dev/null
    rm -rf "${runtime:?}"
}
trap cleanup EXIT
export XDG_RUNTIME_DIR=$runtime PIPEWIRE_RUNTIME_DIR=$runtime PULSE_RUNTIME_PATH=$runtime/pulse
unset DBUS_SESSION_BUS_ADDRESS JACK_DEFAULT_SERVER
mkdir -p "$runtime/log"

pipewire >"$runtime/pw.log" 2>&1 &
pids+=($!)
for _ in $(seq 50); do [ -S "$runtime/pipewire-0" ] && break; sleep 0.1; done
[ -S "$runtime/pipewire-0" ] || { echo "pipewire did not come up" >&2; cat "$runtime/pw.log" >&2; exit 2; }
step 0 "private pipewire on $runtime"

FAKE_EVENT_LOG=$runtime/log OMX_CLAP_UMP_INPUT=jack "$host" -n -p "$port" >"$runtime/host.log" 2>&1 &
pids+=($!)
protocol_wait_ready "$runtime/host.log" || { echo "FAIL the host never said it was ready"; cat "$runtime/host.log"; exit 1; }
exec 3<>/dev/tcp/127.0.0.1/"$port"

n=0
for id in event-log event-log-midi event-log-midi2; do
    reply=$(send "add clap:$fixture#org.omx-clap-host.test.$id $n"); [ "$reply" = "resp $n" ]; step $? "add $id as $n ($reply)"
    reply=$(send "note_input $n"); [ "$reply" = "resp 0 midi_in" ]; step $? "note_input $n is midi_in ($reply)"
    n=$((n + 1))
done

timeout 20 "$probe" effect_0:midi_in effect_1:midi_in effect_2:midi_in >"$runtime/probe.log" 2>&1
step $? "the UMP probe wrote its two cycles into the three midi_in ports"
sed 's/^/     probe: /' "$runtime/probe.log"
# PipeWire's JACK answers another client "8 bit raw midi" for a port registered "32 bit raw UMP" (pipewire-jack 1.6.12):
# the type is not read here. That midi_in carries UMP is what the MIDI 2.0 logger proves below: it is handed a per-note
# pitch bend, which no MIDI 1.0 byte stream can carry
period=$(sed -n 's/^period //p' "$runtime/probe.log")
sleep 0.2

drops=()
for n in 0 1 2; do drops[n]=$(send "note_drops $n"); done
for n in 0 1 2; do reply=$(send "remove $n"); [ "$reply" = "resp 0" ]; step $? "remove $n writes its log ($reply)"; done

# the probe's frames: cycle 0 at 10, 20, 100, 110, 120, 130, 140; cycle 1 at 5 and 6
p=${period:-0}
python3 -I "$here/ump_log_check.py" "$runtime/log" 0 0,10,90,100,110,120,130,$((p - 5)),$((p - 4)) "${drops[0]}" "${drops[1]}" "${drops[2]}"
step $? "what each plugin was handed, value for value and frame for frame (period $p)"

[ "$failures" -eq 0 ] && echo "jack_ump_pw_e2e: all passed" || echo "jack_ump_pw_e2e: $failures failure(s)"
[ "$failures" -eq 0 ]
