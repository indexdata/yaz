#!/bin/sh
# This file is part of the YAZ toolkit.
# Copyright (C) Index Data
# See the file LICENSE for details.

# Commands that do not need a server. yaz-client must not crash.

set -eu
dir=$(mktemp -d "${TMPDIR:-/tmp}/yaz-commands.XXXXXX")
trap 'rm -rf "$dir"' EXIT
trap 'exit 1' HUP INT TERM
: > "$dir/rc"

run_client() {
    env HOME="$dir" ./yaz-client -f "$dir/rc" "$@" \
        < "$dir/input" > "$dir/output" 2>&1 || {
        result=$?
        cat "$dir/output"
        return "$result"
    }
}

# The APDU log is turned off, or the new one can not be opened
printf '%s\n' 'set_apdufile' 'quit' > "$dir/input"
run_client -a "$dir/apdu.log"
printf '%s\n' "set_apdufile $dir/none/apdu.log" 'quit' > "$dir/input"
run_client -a "$dir/apdu.log"

# Update without a connection
printf '%s\n' 'base Default' 'update insert 1 abc' 'quit' > "$dir/input"
run_client
grep 'Not connected yet' "$dir/output" > /dev/null
