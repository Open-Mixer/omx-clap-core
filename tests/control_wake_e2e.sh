#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# The control thread woken by work, never by a clock (docs/control-loop.md, plugin-hostd#377), end to end, in a
# PipeWire of its own: the script re-runs itself in a private user, net, pid and mount namespace with its own /proc,
# starts pipewire on a private runtime dir, and drives omx-clap-host over its socket while it counts the wake-ups of
# the host's control thread (the main thread: tid == pid) from its schedstat, the timeslices it ran.
#
#   idle        three instances, a compressor among them, nothing monitored, no timer, no fd: 0 wake-ups in 10 s
#               (the 50 Hz tick of old made about 500)
#   monitored   one meter monitored: a deadline at the host read rate exists while it is, about 50 a second, and is
#               gone with the connection that set it: 0 wake-ups in 3 s once the controller has reconnected
#   moved       a parameter event the mover's audio thread pushes, with no callback asked, reaches the feedback socket within the old tick's
#               bound (20 ms, 1/hostReadHz), measured from the mover's own CLOCK_MONOTONIC stamp of the push
#
# Exit 0 only when every step held; each step is printed with its number. Nothing here touches the PipeWire of the
# session that runs it.
#
# OMX_CLAP_HOST:    the binary (default ./omx-clap-host)
# JACK_E2E_PORT:    the socket port (default 5574); the feedback port is the next one
# WAKE_IDLE_S:      the idle window in seconds (default 10)

set -u

here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib/protocol_client.sh"
root=$(dirname "$here")
host=${OMX_CLAP_HOST:-$root/omx-clap-host}
port=${JACK_E2E_PORT:-5574}
fbport=$((port + 1))
compressor=$here/fake_compressor.clap
fake=$here/fake.clap
mover=$here/fake_mover.clap

if [ -z "${JACK_E2E_INSIDE:-}" ]; then
    for f in "$host" "$compressor" "$fake" "$mover"; do
        [ -e "$f" ] || { echo "missing $f" >&2; exit 2; }
    done
    JACK_E2E_INSIDE=1 OMX_CLAP_HOST=$host JACK_E2E_PORT=$port \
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

runtime=$(mktemp -d /tmp/omx-clap-host-wake.XXXXXX)
export XDG_RUNTIME_DIR=$runtime PIPEWIRE_RUNTIME_DIR=$runtime PULSE_RUNTIME_PATH=$runtime/pulse
unset DBUS_SESSION_BUS_ADDRESS
pids=()
cleanup() {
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
step 0 "private pipewire on $runtime"

# the mover moves on its 96th block: after it is added, in the moved step, never inside a window; quiet, it asks for no
# callback, so its parameter events alone wake the control thread, from its audio thread
FAKE_LOG=$runtime/fake.log FAKE_MOVER_AT=96 FAKE_MOVER_QUIET=1 "$host" -n -p "$port" -f "$fbport" >"$runtime/host.log" 2>&1 &
host_pid=$!
pids+=($host_pid)
protocol_wait_ready "$runtime/host.log"
step $? "omx-clap-host ready on port $port, feedback on $fbport"

python3 -I - "$port" "$fbport" "$host_pid" "$runtime/fake.log" "${WAKE_IDLE_S:-10}" \
    "clap:$fake#org.omx-clap-host.test.passthrough" "clap:$compressor#org.omx-clap-host.test.compressor" \
    "clap:$mover#org.omx-clap-host.test.mover" <<'PY'
import os, socket, sys, threading, time

port, fbport, pid, fake_log, idle_s = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], float(sys.argv[5])
passthrough, compressor, mover = sys.argv[6], sys.argv[7], sys.argv[8]
failures = 0

def step(ok, what):
    global failures
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    failures += 0 if ok else 1

cmd = socket.create_connection(("127.0.0.1", port))
fb = socket.create_connection(("127.0.0.1", fbport))
lines = []          # (CLOCK_MONOTONIC ns at arrival, line)

def reader():
    buf = b""
    while True:
        try:
            data = fb.recv(65536)
        except OSError:
            return
        if not data:
            return
        now = time.monotonic_ns()
        buf += data
        while b"\0" in buf:
            line, buf = buf.split(b"\0", 1)
            lines.append((now, line.decode(errors="replace")))

threading.Thread(target=reader, daemon=True).start()

def send(line):
    cmd.sendall(line.encode() + b"\0")
    reply = b""
    while not reply.endswith(b"\0"):
        chunk = cmd.recv(65536)
        if not chunk:
            break
        reply += chunk
    return reply[:-1].decode()

def schedstat():
    # the first and third fields of schedstat: the nanoseconds the thread ran, and the timeslices it ran, one per
    # wake-up of a thread that sleeps (a thread that spins runs on in few of them: its time says it)
    with open("/proc/%d/task/%d/schedstat" % (pid, pid)) as f:
        fields = f.read().split()
    return int(fields[0]), int(fields[2])

def window(seconds, cpu=None):
    ran, slices = schedstat()
    time.sleep(seconds)
    ran2, slices2 = schedstat()
    if cpu is not None:
        cpu.append((ran2 - ran) / 1e6)
    return slices2 - slices

step(send("add %s 0" % passthrough) == "resp 0", "add the passthrough as 0")
step(send("add %s 1" % passthrough) == "resp 1", "add the passthrough as 1")
step(send("add %s 2" % compressor) == "resp 2", "add the compressor as 2")
time.sleep(1.0)     # the adds' own work, and the global client's retire, done

cpu = []
n = window(idle_s, cpu)
step(n == 0 and cpu[0] < 5.0, "idle: %d control-thread wake-ups and %.2f ms on a CPU in %.0f s, nothing monitored, no "
     "timer, no fd (want 0, and under 5 ms)" % (n, cpu[0], idle_s))

step(send("monitor_output 2 gain_reduction") == "resp 1", "monitor_output 2 gain_reduction")
n = window(2.0)
step(70 <= n <= 130, "monitored: %d wake-ups in 2 s, the host read rate's deadline while one output is monitored (want "
     "about 100)" % n)
# the monitor ends with the connection that set it (docs/meters.md): the controller reconnects, the first tick stops
# the stale monitor, and its deadline goes with it. (monitor_output_off is not answered by this host: HOST_DISPATCH_HAS_
# MONITOR_OUTPUT_OFF is defined by no plugin-hostd-protocol, so the verb is never registered, base and lane alike.)
cmd.close()
fb.close()
time.sleep(0.3)
cmd = socket.create_connection(("127.0.0.1", port))
fb = socket.create_connection(("127.0.0.1", fbport))
threading.Thread(target=reader, daemon=True).start()
time.sleep(0.5)
n = window(3.0)
step(n == 0, "unmonitored: %d wake-ups in 3 s after the monitor's connection ended, the deadline gone with its work "
     "(want 0)" % n)

step(send("add %s 3" % mover) == "resp 3", "add the mover as 3: it moves its level on its 96th block")
want = "param_set 3 0 0.750000"
arrived = None
for _ in range(100):
    arrived = next((t for t, l in lines if l == want), None)
    if arrived is not None:
        break
    time.sleep(0.05)
# the quiet mover logs its stamp when it is destroyed
step(send("remove 3") == "resp 0", "remove 3: the mover logs when it moved")
moved = None
for _ in range(50):
    try:
        with open(fake_log) as f:
            moved = next((int(l.split()[2]) for l in f if l.split()[1:2] == ["moved_at"]), None)
    except OSError:
        pass
    if moved is not None:
        break
    time.sleep(0.05)
if arrived is None or moved is None:
    step(False, "moved: %s arrived %s, the mover's stamp %s" % (want, arrived, moved))
else:
    ms = (arrived - moved) / 1e6
    step(0 <= ms <= 20.0, "moved: %s reached the feedback socket %.3f ms after the audio thread pushed it (want 0..20, "
         "the old tick's bound)" % (want, ms))
sys.exit(1 if failures else 0)
PY
step $? "the control loop's wake-ups and latencies"

[ "$failures" -eq 0 ]
