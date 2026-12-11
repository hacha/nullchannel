#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 hacha
# Build the host simulator and run the scripts in app/tests (all of them, or the ones named), judged by the exit code:
# 0 passed, 1 an expectation failed, 2 the script itself is wrong.
# Usage: ./test.sh [name ...]      e.g. ./test.sh basic
set -e
cd "$(dirname "$0")"
./build.sh --host >/dev/null
set +e
OUT=app/build/host
fails=0
if [ $# -eq 0 ]; then
    for f in app/tests/*.txt; do set -- "$@" "$(basename "$f" .txt)"; done
fi
for t in "$@"; do
    log=$("$OUT/nullchannel_host" "app/tests/$t.txt" "$OUT" 2>&1)
    rc=$?
    oks=$(printf '%s\n' "$log" | grep -c '^  ok')
    case $rc in
    0) echo "ok    $t ($oks checks)" ;;
    1) echo "FAIL  $t"; printf '%s\n' "$log" | grep FAIL; fails=$((fails + 1)) ;;
    *) echo "ERROR $t (exit $rc)"; printf '%s\n' "$log" | tail -3; fails=$((fails + 1)) ;;
    esac
done
[ $fails -eq 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
