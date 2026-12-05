#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# wake_sabotage.sh: the control loop's wake from the audio thread (src/control_wake.c, docs/control-loop.md) is judged
# green by the gate as the class `wake` (sem_post) only because it is one: in a copy of the tree its sem_post becomes a
# write of the eventfd, what the waker thread does, and make test-rt-gate must read it red as RT-IO at that line, reached
# from an audio root (make test-rt-gate-wake-sabotage). A sed that changes nothing fails the run.
set -u
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT

tar -C "$root" --exclude=./.git --exclude=./build --exclude='*.o' --exclude='*.d' -cf - . | tar -C "$work" -xf -
sed -i 's|^        sem_post(&g_sem);$|        { const uint64_t one = 1; (void)!write(g_eventfd, \&one, sizeof(one)); }|' "$work/src/control_wake.c"
cmp -s "$root/src/control_wake.c" "$work/src/control_wake.c" && { echo "FAIL the sed left src/control_wake.c as it was"; exit 1; }
make -C "$work" test-rt-gate > "$work/log" 2>&1
if ! grep -q -E '^RT-IO write at src/control_wake.c:[0-9]+:[0-9]+ via .*\[audio\] -> .*omx_clap_host_wake' "$work/log"; then
    grep -E '^(RT-|SUMMARY)' "$work/log"
    echo "FAIL the eventfd written from the audio thread's wake is not read red"
    exit 1
fi
echo "ok   the eventfd written in place of sem_post reads red: $(grep -m1 '^RT-IO write at src/control_wake.c' "$work/log")"
