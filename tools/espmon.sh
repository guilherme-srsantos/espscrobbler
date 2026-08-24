#!/usr/bin/env bash
# espmon — single-owner serial monitor with file fan-out.
#
# The ESP32 tty allows only one sane reader (readers race for bytes), so a
# single background process owns the port and appends to a log file. Any
# number of agents/humans can then read simultaneously via the file — no
# port locking, and past output (boot loops, crashes) stays greppable.
#
#   tools/espmon.sh start [port]   begin monitoring (port autodetected)
#   tools/espmon.sh stop           stop the reader, freeing the port
#   tools/espmon.sh status         is the reader running?
#   tools/espmon.sh tail           follow the live log (Ctrl-C to detach)
#   tools/espmon.sh grep PATTERN   search the whole retained log
#   tools/espmon.sh crashes        show register dumps / backtraces, if any
#   tools/espmon.sh clear          truncate the log
#   tools/espmon.sh flash          stop reader -> pio upload -> restart reader
#
# Manual `pio run -t upload` or esptool WILL fail while the reader runs;
# use `flash` (or `stop` first) — the monitor steals boot-ROM responses.

set -euo pipefail

LOG="$PWD/.cache/esp32.log"
PIDFILE="$PWD/.cache/espmon.pid"
BAUD=115200

port() {
  if [[ -n "${1:-}" ]]; then echo "$1"; return; fi
  local g
  for g in /dev/ttyUSB* /dev/ttyACM*; do
    [[ -e "$g" ]] && { echo "$g"; return; }
  done
  echo "no serial port found (pass one explicitly)" >&2; exit 1
}

case "${1:-status}" in
  start)
    mkdir -p "$PWD/.cache"
    if [[ -f "$PIDFILE" ]] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
      echo "already running (pid $(cat "$PIDFILE"))"; exit 0
    fi
    P=$(port "${2:-}")
    stty -F "$P" "$BAUD" raw -echo -crtscts
    # reader owns the port; awk adds host timestamps + flushes per line
    nohup bash -c \
      "exec cat '$P' | awk '{ strftime(\"%H:%M:%S\",systime()); printf \"%s %s\n\", strftime(\"%H:%M:%S\"), \$0; fflush() }' >> '$LOG'" \
      >/dev/null 2>&1 &
    echo $! > "$PIDFILE"
    echo "monitoring $P at $BAUD -> $LOG (pid $(cat "$PIDFILE"))"
    ;;
  stop)
    if [[ -f "$PIDFILE" ]] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
      kill "$(cat "$PIDFILE")" 2>/dev/null || true
      sleep 0.3
    fi
    rm -f "$PIDFILE"
    echo "stopped"
    ;;
  status)
    if [[ -f "$PIDFILE" ]] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
      echo "running (pid $(cat "$PIDFILE")), log: $LOG ($(wc -l < "$LOG" 2>/dev/null || echo 0) lines)"
    else
      echo "not running"
    fi
    ;;
  tail)
    [[ -f "$LOG" ]] || { echo "no log yet — run: tools/espmon.sh start"; exit 1; }
    exec tail -f "$LOG"
    ;;
  grep)
    shift; grep -a "${@:?pattern required}" "$LOG"
    ;;
  crashes)
    grep -an -E 'Guru Meditation|abort\(\)|Backtrace|rst:0x' "$LOG" | tail -20 \
      || echo "no crashes in log"
    ;;
  clear)
    : > "$LOG"; echo "log truncated"
    ;;
  flash)
    "$0" stop
    pio run -e esp32 -t upload
    "$0" start
    ;;
  *)
    sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'
    ;;
esac
