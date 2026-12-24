#!/bin/bash
# Runs a gamemode .amx in an isolated server copy, interpreted or with a compiled component.
# It runs in its own network namespace: nothing outside is reachable, and the database addresses
# lead to fake_mysql.py, which returns no rows.
# Usage: SERVER=folder ./run-gamemode.sh script.amx work-folder seconds [compiled script or folder of them]
# The log is work-folder/server.log. Settings, all optional except LOADER when a compiled script is given:
#   LOADER        the loader component (pawn2native.py --loader)
#   DB_ADDRESSES  database IP addresses the script connects to, answered by the fake database
#   SKIP          components to leave out, such as chat bridges: "discord-bridge exec"
#   STUBS         component with replacements for their natives (pawn2native.py --test-stubs)
#   COMPONENTS    extra components to add
#   PLUGINS, SIDE, EXTRA   plugins, side scripts and extra first plugins, as in config.json: '"streamer"'
set -e
if [ -z "$INSIDE" ]; then INSIDE=1 exec unshare -rn "$(realpath "$0")" "$@"; fi
S="$(realpath "${SERVER:?set SERVER to an open.mp server folder with omp-server and qawno}")"
AMX="$(realpath "$1")"; mkdir -p "$2"; R="$(realpath "$2")"; SECS="$3"; COMP="${4:+$(realpath "$4")}"
cd "$(dirname "$0")"
ip link set lo up
for a in $DB_ADDRESSES; do ip addr add "$a/32" dev lo; done
if ip route get 1.1.1.1 > /dev/null 2>&1; then echo "network is not isolated, stopping"; exit 1; fi
mkdir -p "$R"/{components,gamemodes,plugins}
cp "$S/omp-server" "$S"/lib*.so* "$S/log-core.so" "$R/"; cp "$AMX" "$R/gamemodes/gm.amx"
rm -rf "$R/scripts" "$R/components" "$R/scriptfiles" "$R/filterscripts"; mkdir "$R/components"
cp "$S"/components/* "$R/components/"; rm -f "$R/components/pawn2native-loader.so"
for c in $SKIP; do rm "$R/components/$c.so"; done
cp -r "$S/scriptfiles" "$S/filterscripts" "$R/"
cp "$S/plugins/"*.so "$R/plugins/"
for c in $COMPONENTS; do cp "$c" "$R/components/"; done # extra components, paths without spaces
if [ -n "$COMP" ]; then mkdir -p "$R/scripts"; cp "$LOADER" "$R/components/pawn2native-loader.so"; if [ -d "$COMP" ]; then cp "$COMP"/*.so "$R/scripts/"; else cp "$COMP" "$R/scripts/"; fi; fi
[ -n "$STUBS" ] && cp "$STUBS" "$R/components/"
cat > "$R/config.json" <<J
{"announce":false,"name":"poc","max_players":176,"max_bots":101,"rcon":{"enable":false,"password":"poc_local_only"},"network":{"bind":"127.0.0.1","port":17793,"use_lan_mode":true},"logging":{"enable":false,"use_prefix":false,"use_timestamp":false},"pawn":{"main_scripts":["gm 1"],"side_scripts":[$SIDE],"legacy_plugins":[$EXTRA${PLUGINS-\"Whirlpool\",\"PawnPlus\",\"streamer\"}]}}
J
QUERY_LOG="$R/queries.log" python3 -B fake_mysql.py 3306 0.0.0.0 --empty & DB=$!
cd "$R"; ./omp-server > server.log 2>&1 & P=$!
trap 'kill $P $DB 2>/dev/null' EXIT
for _ in $(seq "$SECS"); do sleep 1; kill -0 $P 2>/dev/null || { wait $P && c=0 || c=$?; echo "server exited early, code $c"; break; }; done
[ -r /proc/$P/stat ] && awk '{printf "cpu seconds: %.2f\n", ($14+$15)/100}' /proc/$P/stat || true
kill $P 2>/dev/null && { timeout 10 tail --pid=$P -f /dev/null; } || true
