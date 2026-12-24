#!/bin/bash
# Builds test.pwn, runs it on the real open.mp interpreter and as translated C++, compares the output.
# Everything generated goes to a work folder outside the repo. The server is an isolated copy on 127.0.0.1.
# Usage: SERVER=folder ./compare.sh [work folder]
set -e
S="$(realpath "${SERVER:?set SERVER to an open.mp server folder with omp-server and qawno}")"
cd "$(dirname "$0")"
O="${1:-$(mktemp -d)}"; R="$O/srv"
mkdir -p "$R/components" "$R/gamemodes" "$R/plugins"
LD_LIBRARY_PATH="$S/qawno" "$S/qawno/pawncc" test.pwn "-o$O/test" '-;+' '-(+' -d2 > "$O/pawncc.txt" || { cat "$O/pawncc.txt"; exit 1; }
cp "$S/omp-server" "$R/"; cp "$S/components/Pawn.so" "$R/components/"
cp "$S/plugins/crashdetect.so" "$R/plugins/"; cp "$O/test.amx" "$R/gamemodes/"

server() { # $1 = legacy plugin list, $2 = output file
	cat > "$R/config.json" <<J
{"announce":false,"name":"poc","rcon":{"enable":false,"password":"poc_local_only"},"network":{"bind":"127.0.0.1","port":17791,"use_lan_mode":true},"logging":{"enable":false,"use_prefix":false,"use_timestamp":false},"pawn":{"main_scripts":["test 1"],"side_scripts":[],"legacy_plugins":[$1]}}
J
	(cd "$R" && exec timeout 60 ./omp-server > "$2" 2>&1) & local pid=$!
	for _ in $(seq 300); do grep -q "Array index out of bounds" "$2" 2>/dev/null && break; sleep 0.2; done
	kill $pid 2>/dev/null || true; wait $pid 2>/dev/null || true
}
clean() { sed -n '/^hello from pawn/,/^before bad index/p' "$1" | grep -v ^TIME; }

server '' "$O/interp.txt"
server '"crashdetect"' "$O/interp-cd.txt"
python3 -B ../src/amx2cpp.py "$O/test.amx" "$O/test-inline.cpp"
python3 -B ../src/amx2cpp.py "$O/test.amx" "$O/test.cpp" --no-inline-floats > /dev/null
for v in test test-inline; do
	g++ -O2 -fno-strict-aliasing -I../src "$O/$v.cpp" host.cpp -o "$O/$v"
	"$O/$v" > "$O/$v.txt"
	if diff <(clean "$O/interp.txt") <(clean "$O/$v.txt"); then echo "$v: output identical"; else echo "$v: OUTPUT DIFFERS"; fi
done
for f in interp-cd interp test test-inline; do echo "== $f"; grep ^TIME "$O/$f.txt"; done
