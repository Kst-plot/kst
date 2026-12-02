#!/bin/sh
# Server side of the SSDB manual remote test (spec §12.5): the database and ssdb-synth.
#
#   server.sh start [-p PORT] [-d STORE] [-m heavy|light] [-b BACKFILL_S] [-l] [-s SYNC_S]
#   server.sh stop  [-d STORE]
#   server.sh status [-d STORE]
#   server.sh restart-db [-d STORE] [-k] [-w WAIT_S]   (soak.py: the database only; synth keeps on)
#   server.sh rss [-d STORE]                            (soak.py: one JSON line of RSS, kB)
#
#   -p  database port (default 47123, open on bee)
#   -d  store directory (default ~/ssdb-phase8-store/remote); deleted and recreated on start
#   -m  field mix: heavy (1370 × 5 Hz, 24 × 500 Hz, 6 × 1 kHz, 2 matrices; ~0.3 MB/s on disk)
#       or light (20, 4, 2, 1; default)
#   -b  history written before going live, s (default 3600)
#   -l  routine lateness: a third of the fields run 0.5–2 s late (§12.4)
#   -s  database --disk-sync-period, s (default: the database's own)
#   -k  restart-db: kill -9 (default SIGTERM)
#   -w  restart-db: seconds between the stop and the start (default 5)
#
# Binaries come from $SSDB_BIN (default ~/programs/ss/cmd-tlm/target/release): `database` and
# `ssdb-synth`, built with `cargo build --release -p database -p ssdb-synth`.
# Logs: STORE/db.log, STORE/synth.log. The synth's manifest (STORE/manifest.json) lets
# ssdb-probe check every value exactly from the client side (copy it there).
set -eu

BIN=${SSDB_BIN:-$HOME/programs/ss/cmd-tlm/target/release}
PORT=47123
STORE=$HOME/ssdb-phase8-store/remote
MIX=light
BACKFILL=3600
LAG=
SYNC=
KILL=TERM
WAIT=5

cmd=${1:-}
[ -n "$cmd" ] && shift
while getopts p:d:m:b:ls:kw: o; do
    case $o in
        p) PORT=$OPTARG ;;
        d) STORE=$OPTARG ;;
        m) MIX=$OPTARG ;;
        b) BACKFILL=$OPTARG ;;
        l) LAG="--lag-fraction 0.33 --lag-ms 500 --lag-max-ms 2000" ;;
        s) SYNC="--disk-sync-period $OPTARG" ;;
        k) KILL=KILL ;;
        w) WAIT=$OPTARG ;;
        *) sed -n '2,25p' "$0"; exit 2 ;;
    esac
done

alive() { [ -f "$1" ] && kill -0 "$(cat "$1")" 2>/dev/null; }

# The database, with the arguments of `start` (kept in STORE/db.args), logging to STORE/$1.
# It keeps files open per field: the heavy mix needs more than the usual soft limit of 1024
# (an ssh session on bee), so raise it (to 65536, or the hard limit if lower).
start_db() {
    ulimit -n 65536 2>/dev/null || ulimit -n "$(ulimit -Hn)" 2>/dev/null || true
    if [ "$(ulimit -n)" != unlimited ] && [ "$(ulimit -n)" -lt 8192 ]; then
        echo "warning: open-file limit $(ulimit -n); the heavy mix needs more" >&2
    fi
    # shellcheck disable=SC2046
    nohup "$BIN/database" $(cat "$STORE/db.args") > "$STORE/$1" 2>&1 &
    echo $! > "$STORE/db.pid"
}

rss_kb() { [ -f "$1" ] && awk '/^VmRSS:/ {print $2}' "/proc/$(cat "$1")/status" 2>/dev/null || true; }

case $cmd in
start)
    if alive "$STORE/db.pid" || alive "$STORE/synth.pid"; then
        echo "already running in $STORE; stop it first" >&2; exit 1
    fi
    case $MIX in
        heavy) MIXARGS= ;;
        light) MIXARGS="--slow 20 --medium 4 --fast 2 --matrices 1" ;;
        *) echo "mix: heavy or light" >&2; exit 2 ;;
    esac
    rm -rf "$STORE"
    mkdir -p "$STORE"
    echo "-R $STORE/db --read-from-disk --port $PORT $SYNC" > "$STORE/db.args"
    start_db db.log
    sleep 2
    alive "$STORE/db.pid" || { echo "database did not start; see $STORE/db.log" >&2; exit 1; }
    # shellcheck disable=SC2086
    nohup "$BIN/ssdb-synth" -t "127.0.0.1:$PORT" $MIXARGS --backfill "$BACKFILL" --noise-bits 8 \
        --seed 1 --stats-every 30 --manifest "$STORE/manifest.json" --ready-file "$STORE/ready" $LAG \
        > "$STORE/synth.log" 2>&1 &
    echo $! > "$STORE/synth.pid"
    echo "database on port $PORT, synth $MIX mix${LAG:+ with lateness}; backfilling $BACKFILL s …"
    while [ ! -f "$STORE/ready" ]; do
        alive "$STORE/synth.pid" || { echo "synth exited; see $STORE/synth.log" >&2; exit 1; }
        sleep 5
    done
    echo "live. Store: $STORE"
    ;;
stop)
    # waits for each to exit (the database flushes on TERM), so a `start` straight after works
    for k in synth db; do
        if alive "$STORE/$k.pid"; then
            kill "$(cat "$STORE/$k.pid")"
            n=0
            while alive "$STORE/$k.pid" && [ $n -lt 300 ]; do sleep 0.1; n=$((n + 1)); done
            if alive "$STORE/$k.pid"; then echo "$k did not exit in 30 s" >&2; exit 1; fi
            echo "stopped $k"
        fi
    done
    ;;
status)
    for k in db synth; do
        if alive "$STORE/$k.pid"; then echo "$k: running ($(cat "$STORE/$k.pid"))"; else echo "$k: stopped"; fi
    done
    [ -f "$STORE/synth.log" ] && tail -n 2 "$STORE/synth.log"
    ;;
restart-db)
    # Prints the stop and start times (ns since the epoch) for the soak's lost-write spans.
    alive "$STORE/db.pid" || { echo "database not running in $STORE" >&2; exit 1; }
    pid=$(cat "$STORE/db.pid")
    t_stop=$(date +%s%N)
    kill -s "$KILL" "$pid"
    n=0
    while kill -0 "$pid" 2>/dev/null; do
        n=$((n + 1)); [ $n -gt 600 ] && { echo "database $pid did not exit" >&2; exit 1; }
        sleep 0.05
    done
    t_exit=$(date +%s%N)
    sleep "$WAIT"
    start_db "db-$(date +%Y%m%d-%H%M%S).log"
    t_start=$(date +%s%N)
    sleep 1
    alive "$STORE/db.pid" || { echo "database did not restart; see $STORE" >&2; exit 1; }
    echo "{\"signal\": \"$KILL\", \"t_stop_ns\": $t_stop, \"t_exit_ns\": $t_exit, \"t_start_ns\": $t_start}"
    ;;
rss)
    echo "{\"t\": $(date +%s), \"db_kb\": $(rss_kb "$STORE/db.pid" | grep . || echo null), \"synth_kb\": $(rss_kb "$STORE/synth.pid" | grep . || echo null)}"
    ;;
*)
    sed -n '2,25p' "$0"; exit 2 ;;
esac
