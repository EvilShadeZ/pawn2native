#!/bin/bash
# Runs a script on an isolated server copy (127.0.0.1): interpreted, then compiled and loaded by the loader component.
# Usage: SERVER=folder ./compare-server.sh test|components|plugins [work folder]
set -e
S="$(realpath "${SERVER:?set SERVER to an open.mp server folder with omp-server and qawno}")"
cd "$(dirname "$0")"
N="$1"; O="${2:-$(mktemp -d)}/server-$N"; R="$O/srv"
mkdir -p "$R/components" "$R/gamemodes" "$R/plugins"
LD_LIBRARY_PATH="$S/qawno" "$S/qawno/pawncc" "$N.pwn" "-i$S/qawno/include" "-o$O/$N" '-;+' '-(+' -d2 > "$O/pawncc.txt" 2>&1 || { cat "$O/pawncc.txt"; exit 1; }
cp "$S/omp-server" "$R/"; cp "$O/$N.amx" "$R/gamemodes/"
cp "$S/"lib*.so* "$S/log-core.so" "$R/"; cp "$S/components/pawnraknet.cfg" "$R/components/"
cp "$S/plugins/"{crashdetect,streamer,PawnPlus,Whirlpool}.so "$R/plugins/"
for c in Actors Checkpoints Classes CustomModels Dialogs GangZones Menus Objects Pawn Pickups TextDraws TextLabels Timers Variables Vehicles sscanf LegacyNetwork mysql pawnraknet; do cp "$S/components/$c.so" "$R/components/"; done
mkdir -p "$R/scripts"; rm -f "$R/components/pawn2native-loader.so"
python3 -B ../build_loader.py "$O/loader.so" > "$O/build.txt" && python3 -B ../pawn2native.py "$O/$N.amx" --work "$O/work" -o "$R/scripts/$N.so" >> "$O/build.txt" || { cat "$O/build.txt"; exit 1; }

python3 -B fake_mysql.py 17792 & DB=$!; trap 'kill $DB' EXIT
server() { # $1 = plugins, $2 = output
	cat > "$R/config.json" <<J
{"announce":false,"name":"poc","rcon":{"enable":false,"password":"poc_local_only"},"network":{"bind":"127.0.0.1","port":17791,"use_lan_mode":true},"logging":{"enable":false,"use_prefix":false,"use_timestamp":false},"pawn":{"main_scripts":["$N 1"],"side_scripts":[],"legacy_plugins":[$1]}}
J
	rm -f "$2"
	(cd "$R" && exec timeout 15 ./omp-server > "$2" 2>&1) & local pid=$!
	for _ in $(seq 60); do grep -q "Array index out of bounds" "$2" 2>/dev/null && break; kill -0 $pid 2>/dev/null || break; sleep 0.2; done
	kill $pid 2>/dev/null || true; wait $pid 2>/dev/null || true
}
clean() { sed -n '/^hello from pawn\|^components start\|^hooked OnGameModeInit/,/^before bad index/p' "$1" | grep -v ^TIME; }
server '"Whirlpool","PawnPlus","streamer"' "$O/interp.txt"
cp "$O/loader.so" "$R/components/pawn2native-loader.so"
server '"Whirlpool","PawnPlus","streamer"' "$O/native.txt"
server '"crashdetect","Whirlpool","PawnPlus","streamer"' "$O/native-cd.txt"
BAD=0
for f in native native-cd; do
	grep "compiled code active" "$O/$f.txt" || { echo "$f: COMPILED CODE NOT ACTIVE"; BAD=1; }
	[ -n "$(clean "$O/interp.txt")" ] && diff <(clean "$O/interp.txt") <(clean "$O/$f.txt") && echo "$f: output identical" || { echo "$f: OUTPUT DIFFERS"; BAD=1; }
done
for f in interp native native-cd; do echo "== $f"; grep '^TIME\|bounds' "$O/$f.txt" || true; done
exit $BAD
