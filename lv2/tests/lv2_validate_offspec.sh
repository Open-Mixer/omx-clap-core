#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# lv2_validate_offspec.sh <bundle>: validates an LV2 fixture bundle that holds, on purpose, shapes the LV2
# specifications do not define and real plugins and hosts use (lv2/tests/fixtures/omx-patch-order.lv2 says which and
# why), and passes when lv2_validate reports those and nothing else:
#   pg:group on a named subject (an lv2:Parameter; a port is a blank node here): "Subject not in domain lv2:Port";
#   lv2core's displayPriority (the specifications' word is pprops:displayPriority): "Use of undefined property" and
#     "has no label".
# Any other error, or no "Found N errors" summary (lv2_validate did not run), fails. Prints the summary, then each
# error it refuses.
set -u
b=${1:?usage: lv2_validate_offspec.sh <bundle>}
out=$(lv2_validate "$b"/*.ttl 2>&1)
printf '%s\n' "$out" | grep '^Found [0-9]* errors' || { echo "FAIL $b: lv2_validate gave no summary"; printf '%s\n' "$out" | tail -5; exit 1; }
printf '%s\n' "$out" | awk -v b="$b" '
    function judge(   ok) {
        if (msg == "") return
        ok = 0
        if (msg == "Subject not in domain <http://lv2plug.in/ns/lv2core#Port>" && a[2] == "http://lv2plug.in/ns/ext/port-groups#group" && a[1] ~ /:/) ok = 1
        if (msg == "Use of undefined property" && a[2] == "http://lv2plug.in/ns/lv2core#displayPriority") ok = 1
        if (msg == "Property <http://lv2plug.in/ns/lv2core#displayPriority> has no label") ok = 1
        if (ok) known++; else { bad++; printf "FAIL %s: lv2_validate: %s %s %s %s\n", b, msg, a[1], a[2], a[3] }
        msg = ""; n = 0; delete a
    }
    /^error: / { judge(); msg = substr($0, 8); next }
    /^warning: / { judge(); next }
    /^[ \t]+[^ \t]/ { if (msg != "") { sub(/^[ \t]+/, ""); a[++n] = $0 }; next }
    { judge() }
    END { judge(); if (bad) exit 1; printf "ok   %s: only its %d declared deviations\n", b, known }'
