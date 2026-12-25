#!/bin/bash
# Legacy plugins with a compiled script: pp_foreach, PawnPlus threads and forks, return values with pp_hooks, the streamer, a crash inside
# a native with crashdetect, PawnPlus after the start (direct.pwn), and a native of another plugin that pauses (sleeps.pwn). Every script runs as Pawn and compiled on isolated
# servers (127.0.0.1), and the output has to be the same.
# Usage: SERVER=folder [INCLUDES=folder] [PLUGINS=folder] ./run-legacy.sh [work folder]
# With DIRECT=0, direct_callbacks is off. PORT is the first of about 20 ports to use.
# The server needs crashdetect, PawnPlus and streamer in plugins. Their includes, pp_foreach, pp_hooks and pp_unique
# (github.com/itsneufox) come from INCLUDES or qawno/include. PLUGINS can hold other versions of the plugins, such as
# PawnPlus 1.6, which pp_hooks needs for late hooks on callbacks.
S="$(realpath "${SERVER:?set SERVER to an open.mp server folder with omp-server and qawno}")"
PL="$(realpath "${PLUGINS:-$S/plugins}")"
I="$(realpath "${INCLUDES:-$S/qawno/include}")"
cd "$(dirname "$0")"
O="$(realpath "${1:-$(mktemp -d)}")"; PORT=${PORT:-17800}
SETTINGS=; [ "$DIRECT" = 0 ] && SETTINGS='"direct_callbacks":false'
SCRIPTS="foreach returns pauses threads forks direct sleeps streamer crash"
grep -q PPHooks_HookFunctions "$I/pp_hooks.inc" && SCRIPTS="$SCRIPTS hooks function-hooks"

server() { # folder, script, plugins, last line, output file, port
	cat > "$1/config.json" <<J
{"announce":false,"name":"test","rcon":{"enable":false,"password":"local_test_only"},"max_bots":10,"network":{"bind":"127.0.0.1","port":$6,"use_lan_mode":true},"logging":{"enable":false,"use_prefix":false,"use_timestamp":false},"pawn":{"main_scripts":["$2 1"],"side_scripts":[],"legacy_plugins":[$3]},"pawn2native":{$SETTINGS}}
J
	(cd "$1" && ulimit -c 0 && exec timeout -k 2 20 ./omp-server > "$5" 2>&1) & local pid=$!
	for _ in $(seq 100); do grep -q "^$4" "$5" 2>/dev/null && break; kill -0 $pid 2>/dev/null || break; sleep 0.2; done
	kill $pid 2>/dev/null; wait $pid 2>/dev/null
}
# The script's own lines, or for a crash what crashdetect says about the script. The native part has addresses in it,
# and the names of natives are not known in compiled code (see crashdetect in the wiki).
lines() {
	if [ "$2" = crash ]; then sed -n '/^crash start/,/Native backtrace/p' "$1" | grep -v 'Native backtrace' | sed 's/ native .*/ native/'
	else sed -n "/^$2 start/,/^$2 end/p" "$1" | grep -v '^\[connection\]\|^\[pawn2native\]'; fi
}
check() { # script, plugins, name, port, case, compiled script if it has another name
	local n="$1" out="$O/$3" R="$O/server-$3" last="$1 end" complete="^$1 end" f
	[ $n = crash ] && last="never" complete="AMX backtrace"
	rm -rf "$R"; mkdir -p "$R"/{components,gamemodes,plugins,scripts,scriptfiles}
	cp "$S/omp-server" "$R/" # the server looks for its files next to itself
	for f in "$S/"lib*.so* "$S/log-core.so"; do ln -s "$f" "$R/"; done
	for f in crashdetect streamer PawnPlus; do [ -f "$PL/$f.so" ] && ln -s "$PL/$f.so" "$R/plugins/" || ln -s "$S/plugins/$f.so" "$R/plugins/"; done
	ln -s "$O/crash-plugin.so" "$O/pause-plugin.so" "$R/plugins/"
	for f in Actors Checkpoints Classes CustomModels Dialogs GangZones Menus NPCs Objects Pawn Pickups TextDraws TextLabels Timers Variables Vehicles; do ln -s "$S/components/$f.so" "$R/components/"; done
	cp "$O/$n.amx" "$R/gamemodes/"; echo "$5" > "$R/scriptfiles/case.txt"
	server "$R" $n "$2" "$last" "$out-pawn.txt" $4
	cp "$O/loader.so" "$R/components/pawn2native-loader.so"; cp "$O/${6:-$n}.so" "$R/scripts/$n.so"
	server "$R" $n "$2" "$last" "$out-native.txt" $4
	if [ -z "$6" ] && [ -f "$O/$n-embed.so" ]; then
		cp "$O/$n-embed.so" "$R/scripts/$n.so"; cp "$O/empty.amx" "$R/gamemodes/"; rm "$R/gamemodes/$n.amx"
		server "$R" empty "$2" "$last" "$out-embed.txt" $4
	fi
	rm -rf "$R"
	lines "$out-pawn.txt" $n > "$out-pawn.lines"; lines "$out-native.txt" $n > "$out-native.lines"
	if [ -z "$6" ] && [ -f "$O/$n-embed.so" ]; then
		lines "$out-embed.txt" $n > "$out-embed.lines"
		diff "$out-pawn.lines" "$out-embed.lines" || { echo "$3 with --embed: FAILED, see $out-embed.txt"; return 1; }
	fi
	if grep -q "$complete" "$out-pawn.lines" && grep -q "compiled code active" "$out-native.txt" && diff "$out-pawn.lines" "$out-native.lines"; then
		echo "$3: same output, $(wc -l < "$out-pawn.lines") lines"
	else echo "$3: FAILED, see $out-*.txt"; return 1; fi
}

for f in crash-plugin pause-plugin; do g++ -m32 -shared -fPIC -nostdlib -ffreestanding -O1 $f.cpp -o "$O/$f.so" || exit 1; done
python3 -B ../pawn2native.py --loader "$O/loader.so" > "$O/loader.txt" 2>&1 || { cat "$O/loader.txt"; exit 1; }
build() {
	local pauses=; [ $1 = sleeps ] && pauses="--pauses PauseFor"
	LD_LIBRARY_PATH="$S/qawno" "$S/qawno/pawncc" $1.pwn "-i$I" "-i$S/qawno/include" "-o$O/$1" '-;+' '-(+' -d2 > "$O/$1-pawncc.txt" 2>&1 || { cat "$O/$1-pawncc.txt"; return 1; }
	python3 -B ../pawn2native.py "$O/$1.amx" $pauses --work "$O/work-$1" -o "$O/$1.so" > "$O/$1-build.txt" || { cat "$O/$1-build.txt"; return 1; }
	[ $1 != sleeps ] || python3 -B ../pawn2native.py "$O/$1.amx" --work "$O/work-$1-unnamed" -o "$O/$1-unnamed.so" > "$O/$1-unnamed.txt" || return 1
	case $1 in crash|forks|direct) return;; esac # Pawn functions have no names or lines with --embed, and amx_fork needs the original code
	python3 -B ../pawn2native.py "$O/$1.amx" --embed $pauses --work "$O/work-$1-embed" -o "$O/$1-embed.so" > "$O/$1-embed.txt" || { cat "$O/$1-embed.txt"; return 1; }
}
LD_LIBRARY_PATH="$S/qawno" "$S/qawno/pawncc" ../empty.pwn "-o$O/empty" > /dev/null
wait_all() { local bad=0 p; for p in "$@"; do wait $p || bad=1; done; return $bad; }
P=(); for n in $SCRIPTS; do build $n & P+=($!); done; wait_all "${P[@]}" || exit 1

BAD=0; P=()
start() { # four servers at a time
	local port=$((PORT++))
	# PawnPlus sometimes stops the server when a thread ends, with plain Pawn too. So threads gets more tries.
	{ check "$1" "$2" "$3" $port "$4" "$5" || { [ $1 = threads ] && { check "$1" "$2" "$3" $port || check "$1" "$2" "$3" $port; }; }; } & P+=($!)
	[ ${#P[@]} -lt 4 ] || { wait_all "${P[@]}" || BAD=1; P=(); }
}
start foreach '"PawnPlus"' foreach
start foreach '"crashdetect","PawnPlus"' foreach-crashdetect
start returns '"PawnPlus"' returns
start returns '"crashdetect","PawnPlus"' returns-crashdetect
start pauses '"PawnPlus"' pauses
start threads '"PawnPlus"' threads
start forks '"PawnPlus"' forks
start direct '"PawnPlus"' direct
start sleeps '"pause-plugin"' sleeps
start sleeps '"pause-plugin"' sleeps-unnamed '' sleeps-unnamed
start streamer '"streamer"' streamer
start streamer '"crashdetect","PawnPlus","streamer"' streamer-all
for c in 1 2 3 4; do start crash '"crashdetect","crash-plugin"' crash-$c $c; done
start crash '"crashdetect","PawnPlus","crash-plugin"' crash-pawnplus 4
case "$SCRIPTS" in *function-hooks) start hooks '"PawnPlus"' hooks; start function-hooks '"PawnPlus"' function-hooks;; esac
wait_all "${P[@]}" || BAD=1
exit $BAD
