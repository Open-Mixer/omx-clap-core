#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# An instrument heads a chain (#300, docs/chain.md Sources): the most common Zynthian chain, a synth followed by its
# effects, in one JACK client, in a PipeWire of its own (the script re-runs itself in a private user, net, pid and mount
# namespace, as tests/jack_synth_e2e.sh does). A note is played into the head's midi_in by tests/jack_synth_probe and
# the chain's outputs are measured:
#
#   1 the stereo synth (tests/fake_synth.clap, CLAP dialect, no audio input) alone: a note at velocity 100 is 0.5567 RMS
#   2 "chain 7 10 11", the synth then tests/fault-14.clap (2 in, 2 out, x 0.1): resp 0, one node, the head's ports
#     midi_in, out_1 and out_2 and no input; the same note is 0.05567 RMS on both outputs (-20 dB), silence before and
#     after, and the gain's own ports are gone
#   3 the mono synth (synth-midi, MIDI dialect, 0 in, 1 out) heading the same gain: the head's client registers out_2
#     for the stereo last member, and the note is 0.05567 on both
#   4 two instruments in one chain, a layer (Sfizz and Pianoteq): the stereo synth, the mono synth (fed the head's
#     midi_in), the gain: one node, the note at twice the level, 0.11133; each synth alone (the other bypassed) 0.05567
#   5 an instrument chain_expect adds at a chain's end joins after the gain, summed: 0.05567 + 0.5567 = 0.61237
#   6 an instrument that declares an audio input (synth-in, as Pianoteq's LV2): a source by its "instrument" feature,
#     handed silence as a layer: after the synth 0.11133, at the head of the gain 0.05567
#   7 what reaches an instrument's declared input at the head is heard, as in a client of its own (#310, an LSP sampler
#     with nothing loaded passes its input): 0.75 own, 0.75 heading a chain of one, 0.075 heading the gain
#
# OMX_CLAP_HOST: the binary (default ./omx-clap-host); CHAIN_INSTRUMENT_PORT: the socket port (default 5571)

set -u

here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib/protocol_client.sh"
root=$(dirname "$here")
host=${OMX_CLAP_HOST:-$root/omx-clap-host}
port=${CHAIN_INSTRUMENT_PORT:-5571}
synth=$here/fake_synth.clap
gain_clap=$here/fault-14.clap
probe=$here/jack_synth_probe
meter_source=$here/jack_meter_source

if [ -z "${CHAIN_INSTRUMENT_INSIDE:-}" ]; then
    for f in "$host" "$synth" "$gain_clap" "$probe" "$meter_source"; do
        [ -e "$f" ] || { echo "missing $f" >&2; exit 2; }
    done
    CHAIN_INSTRUMENT_INSIDE=1 OMX_CLAP_HOST=$host CHAIN_INSTRUMENT_PORT=$port \
        exec unshare --user --map-root-user --net --pid --fork --mount-proc "$0" "$@"
fi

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
run() { timeout 10 "$@"; }

runtime=$(mktemp -d /tmp/omx-chain-instrument.XXXXXX)
export XDG_RUNTIME_DIR=$runtime PIPEWIRE_RUNTIME_DIR=$runtime PULSE_RUNTIME_PATH=$runtime/pulse
unset DBUS_SESSION_BUS_ADDRESS
pids=()
cleanup() {
    exec 3>&- 2>/dev/null
    for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done
    kill -TERM -- -1 2>/dev/null
    wait 2>/dev/null
    rm -rf "${runtime:?}"
}
trap cleanup EXIT
[ "$$" = 1 ]; step $? "pid 1 of a private pid namespace"
ip link set lo up

pipewire >"$runtime/pw.log" 2>&1 &
pids+=($!)
for _ in $(seq 50); do [ -S "$runtime/pipewire-0" ] && break; sleep 0.1; done
[ -S "$runtime/pipewire-0" ] || { echo "pipewire did not come up" >&2; cat "$runtime/pw.log" >&2; exit 2; }

"$host" -n -p "$port" >"$runtime/host.log" 2>&1 &
pids+=($!)
protocol_wait_ready "$runtime/host.log"
step $? "omx-clap-host ready on port $port"
exec 3<>"/dev/tcp/127.0.0.1/$port"
PROTOCOL_TIMEOUT=10
expect() {
    local reply
    reply=$(send "$1")
    [ "$reply" = "$2" ]
    step $? "$1 -> $reply (want $2)"
}
ports() { run pw-link -i 2>/dev/null; run pw-link -o 2>/dev/null; }
graph_has() { ports | grep -q -x -F "$1"; }
nodes() { run pw-dump 2>/dev/null | grep -c "\"node.name\": \"$1\""; }
num() { echo "$1" | awk -v n="$2" '{print $n}'; }
near() { awk -v a="$1" -v b="$2" -v t="$3" 'BEGIN { d = a - b; if (d < 0) d = -d; exit !(d <= t) }'; }
dbfs() { awk -v a="$1" 'BEGIN { if (a <= 0) print "-inf"; else printf "%.2f", 20 * log(a) / log(10) }'; }
wait_gone() { for _ in $(seq 50); do graph_has "$1" || return 0; sleep 0.1; done; return 1; }
wait_has() { for _ in $(seq 50); do graph_has "$1" && return 0; sleep 0.1; done; return 1; }

# play <label> <midi_in> <want on100 RMS> <outputs...>: the probe's line, each figure held, the level in dBFS said
play() {
    local label=$1 midi=$2 want=$3 line before on100 after
    shift 3
    line=$(run "$probe" "$midi" "$@" 2>"$runtime/probe.log")
    step $? "$label: the probe played a note into $midi, heard on $*: $line"
    # an empty or short line is no measurement: every figure below would read 0 and pass
    [ "$(echo "$line" | awk '{print NF}')" = 5 ]; step $? "$label: the probe's line has its five figures"
    before=$(num "$line" 1); on100=$(num "$line" 2); after=$(num "$line" 4)
    near "$before" 0 0.000001; step $? "$label: silence before the note ($before)"
    near "$on100" "$want" "$(awk -v w="$want" 'BEGIN { print w * 0.04 }')"
    step $? "$label: velocity 100 is $want RMS: $on100, $(dbfs "$on100") dBFS"
    near "$after" 0 0.000001; step $? "$label: silence after the note off ($after)"
}

# 1. the stereo synth alone, the reference
expect "add clap:$synth#org.omx-clap-host.test.synth 10" "resp 10"
expect "add clap:$gain_clap#org.openmixer.fault.14 11" "resp 11"
wait_has "effect_10:out_2"; step $? "effect_10 has its outputs"
! graph_has "effect_10:in_1"; step $? "the synth has no audio input"
play "the synth alone" "effect_10:midi_in" 0.5567 "effect_10:out_1" "effect_10:out_2"

# 2. the synth heads a chain: one node, the walk starts at its output, the gain after it heard at -20 dB
expect "chain 7 10 11" "resp 0"
wait_gone "effect_11:in_1"; step $? "the gain's own ports are gone: it runs in the synth's client"
[ "$(nodes effect_11)" = 0 ] && [ "$(nodes effect_10)" = 1 ]; step $? "one node, effect_10, for the chain of two"
graph_has "effect_10:midi_in" && graph_has "effect_10:out_1" && graph_has "effect_10:out_2" && ! graph_has "effect_10:in_1"
step $? "the chain's node is the synth's: midi_in, out_1, out_2, no input"
grep -q -E "^chain 7: effect_10 effect_11 in effect_10's client" "$runtime/host.log"; step $? "the read-back names the synth the head"
play "synth -> gain x 0.1" "effect_10:midi_in" 0.05567 "effect_10:out_1" "effect_10:out_2"

# 3. a mono synth (one output) heads a stereo gain: the head registers out_2 for the last member's width
expect "add clap:$synth#org.omx-clap-host.test.synth-midi 12" "resp 12"
expect "add clap:$gain_clap#org.openmixer.fault.14 13" "resp 13"
wait_has "effect_12:out_1"; step $? "the mono synth has its output"
expect "chain 8 12 13" "resp 0"
wait_has "effect_12:out_2"; step $? "the mono head's client registers out_2 for the stereo gain after it"
play "mono synth -> stereo gain x 0.1" "effect_12:midi_in" 0.05567 "effect_12:out_1" "effect_12:out_2"

# 4. two instruments in one chain, a layer (Zynthian's Sfizz and Pianoteq): the stereo synth heads, the mono synth after
# it hears the head's midi_in and its output is summed with the head's, then the gain. One note at velocity 100 into
# effect_14:midi_in: two sines of the same key from the same frame, 2 x 0.05567 = 0.11133; each instrument's share alone
# by bypassing the other, 0.05567 each
expect "add clap:$synth#org.omx-clap-host.test.synth 14" "resp 14"
expect "add clap:$synth#org.omx-clap-host.test.synth-midi 15" "resp 15"
expect "add clap:$gain_clap#org.openmixer.fault.14 16" "resp 16"
wait_has "effect_16:out_2"; step $? "the layer's three instances have their ports"
expect "chain 9 14 15 16" "resp 0"
wait_gone "effect_15:out_1"; step $? "the second synth runs in the first's client: its ports are gone"
[ "$(nodes effect_15)" = 0 ] && [ "$(nodes effect_16)" = 0 ] && [ "$(nodes effect_14)" = 1 ]; step $? "one node, effect_14, for the layer and its gain"
play "synth + synth-midi -> gain x 0.1, both" "effect_14:midi_in" 0.11133 "effect_14:out_1" "effect_14:out_2"
expect "bypass 15 1" "resp 0"
sleep 0.3
play "the head synth alone (synth-midi bypassed)" "effect_14:midi_in" 0.05567 "effect_14:out_1" "effect_14:out_2"
expect "bypass 15 0" "resp 0"
expect "bypass 14 1" "resp 0"
sleep 0.3
play "the second synth alone (the head bypassed), fed the head's notes" "effect_14:midi_in" 0.05567 "effect_14:out_1" "effect_14:out_2"
expect "bypass 14 0" "resp 0"

# 5. an instrument chain_expect adds at a chain's end joins too, a layer after the gain: 0.05567 + 0.5567 = 0.61237
expect "chain_expect 17 7" "resp 0"
expect "add clap:$synth#org.omx-clap-host.test.synth-midi 17" "resp 17"
grep -q -E "^chain 7: effect_10 effect_11 effect_17 in effect_10's client" "$runtime/host.log"; step $? "the read-back names it after the gain"
play "synth -> gain x 0.1, + synth-midi after it" "effect_10:midi_in" 0.61237 "effect_10:out_1" "effect_10:out_2"

# 6. an instrument that declares an audio input (synth-in, as Pianoteq's LV2 does; it adds that input to its output):
# a chain takes it as a source by its "instrument" feature, hands it silence, feeds it the head's notes and sums it. As
# a layer after the synth: 2 x 0.05567 = 0.11133 (the walk handed to its input would read 0.16700); at the head of the
# gain: 0.05567, its input port kept on the head's client and not heard
expect "add clap:$synth#org.omx-clap-host.test.synth 20" "resp 20"
expect "add clap:$synth#org.omx-clap-host.test.synth-in 21" "resp 21"
expect "add clap:$gain_clap#org.openmixer.fault.14 22" "resp 22"
wait_has "effect_21:in_1"; step $? "synth-in has an audio input in a client of its own"
expect "chain 10 20 21 22" "resp 0"
wait_gone "effect_21:in_1"; step $? "synth-in runs in the synth's client"
play "synth + synth-in (an instrument with an input) -> gain x 0.1" "effect_20:midi_in" 0.11133 "effect_20:out_1" "effect_20:out_2"
expect "add clap:$synth#org.omx-clap-host.test.synth-in 23" "resp 23"
expect "add clap:$gain_clap#org.openmixer.fault.14 24" "resp 24"
expect "chain 11 23 24" "resp 0"
graph_has "effect_23:in_1" && graph_has "effect_23:midi_in"; step $? "synth-in heads the chain: its input port and midi_in on the node"
play "synth-in heading the gain" "effect_23:midi_in" 0.05567 "effect_23:out_1" "effect_23:out_2"

# 7. what reaches an instrument's declared input is heard at the head as in a client of its own (#310): an LSP sampler
# with no sample loaded passes its input, and read -12.0 dBFS at place=own and silence at place=chain. jack_meter_source
# plays 0.5 + 0.25 = 0.75 into synth-in's one input, which it adds to both outputs; the probe's window before its note
# reads it. Own: 0.75 RMS. Heading a chain of one, then heading the gain: 0.75 and 0.075, never 0
# held <label> <want RMS> <outputs...>: the probe's window before its note, what reaches the outputs with no note played
held() {
    local label=$1 want=$2 line before
    shift 2
    line=$(run "$probe" "$midi_held" "$@" 2>"$runtime/probe.log")
    [ "$(echo "$line" | awk '{print NF}')" = 5 ]; step $? "$label: the probe's line has its five figures: $line"
    before=$(num "$line" 1)
    near "$before" "$want" "$(awk -v w="$want" 'BEGIN { print w * 0.04 }')"
    step $? "$label: the input heard before any note, $want RMS: $before, $(dbfs "$before") dBFS"
}
expect "add clap:$synth#org.omx-clap-host.test.synth-in 25" "resp 25"
wait_has "effect_25:in_1"; step $? "synth-in has its input in a client of its own"
"$meter_source" effect_25:in_1 effect_25:in_1 >"$runtime/source.log" 2>&1 &
pids+=($!)
for _ in $(seq 50); do grep -q playing "$runtime/source.log" && break; sleep 0.1; done
grep -q playing "$runtime/source.log"; step $? "the source plays 0.5 + 0.25 into effect_25:in_1"
midi_held=effect_25:midi_in
held "synth-in in a client of its own (place=own)" 0.75 "effect_25:out_1" "effect_25:out_2"
expect "chain 12 25" "resp 0"
held "synth-in heading a chain of one (place=chain)" 0.75 "effect_25:out_1" "effect_25:out_2"
expect "add clap:$gain_clap#org.openmixer.fault.14 26" "resp 26"
expect "chain 12 25 26" "resp 0"
graph_has "effect_25:in_1"; step $? "the chain's node keeps the head's input port"
held "synth-in heading the gain" 0.075 "effect_25:out_1" "effect_25:out_2"

if [ "$failures" -ne 0 ]; then
    echo "FAIL chain instrument: $failures step(s)"
    exit 1
fi
echo "ok   chain instrument: instruments head and layer in a chain, their effects heard after them"
