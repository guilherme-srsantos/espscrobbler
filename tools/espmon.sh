#!/usr/bin/env bash
# espmon — single-owner serial monitor with file fan-out.
#
# The ESP32 tty allows only one sane reader (readers race for bytes), so a
# single background process owns the port and appends to a log file. Any
# number of agents/humans can then read simultaneously via the file — no
# port locking, and past output (boot loops, crashes) stays greppable.
# tools/espmon.awk filters binary noise and CR from the stream.
#
#   tools/espmon.sh start [port]   begin monitoring (port autodetected)
#   tools/espmon.sh stop           stop the reader, freeing the port
#   tools/espmon.sh status         is the reader running?
#   tools/espmon.sh tail           follow the live log (Ctrl-C to detach)
#   tools/espmon.sh grep PATTERN   search the whole retained log
#   tools/espmon.sh crashes        show register dumps / backtraces, if any
#   tools/espmon.sh clear          truncate the log
#   tools/espmon.sh flash          stop reader -> pio upload -> restart reader
#   tools/espmon.sh reset          hard-reset the board, keep the reader attached
#
# Manual `pio run -t upload` or esptool WILL fail while the reader runs;
# use `flash` (or `stop` first) — the monitor steals boot-ROM responses.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$SCRIPT_DIR/.." && pwd)
LOG="$ROOT/.cache/esp32.log"
PIDFILE="$ROOT/.cache/espmon.pid"
BAUD=115200
ESPTOOL="$HOME/.platformio/packages/tool-esptoolpy/esptool.py"

port() {
  if [[ -n "${1:-}" ]]; then echo "$1"; return; fi
  local g
  for g in /dev/ttyUSB* /dev/ttyACM*; do
    [[ -e "$g" ]] && { echo "$g"; return; }
  done
  echo "no serial port found (pass one explicitly)" >&2; exit 1
}

running() {
  [[ -f "$PIDFILE" ]] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null
}

case "${1:-status}" in
  start)
    mkdir -p "$ROOT/.cache"
    if running; then
      echo "already running (pid $(cat "$PIDFILE"))"; exit 0
    fi
    P=$(port "${2:-}")
    # raw, no echo, no flow control — esptool leaves RTS/CTS enabled, which
    # truncates lines if not reset on every attach
    stty -F "$P" "$BAUD" raw -echo -crtscts
    # setsid: own process group, so `stop` kills cat+awk without orphans
    setsid bash -c \
      "exec cat '$P' | LC_ALL=C awk -f '$SCRIPT_DIR/espmon.awk' >> '$LOG'" \
      >/dev/null 2>&1 &
    echo $! > "$PIDFILE"
    echo "monitoring $P at $BAUD -> $LOG (pid $(cat "$PIDFILE"))"
    ;;
  stop)
    if running; then
      kill -- "-$(cat "$PIDFILE")" 2>/dev/null \
        || kill "$(cat "$PIDFILE")" 2>/dev/null || true
      sleep 0.3
    fi
    rm -f "$PIDFILE"
    echo "stopped"
    ;;
  status)
    if running; then
      echo "running (pid $(cat "$PIDFILE")), log: $LOG ($(wc -l < "$LOG") lines)"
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
    sleep 1   # let esptool's reset handshake finish before re-attaching
    "$0" start
    ;;
  reset)
    # hard-reset via esptool; attach the reader first so early output is
    # captured. esptool's port close re-enumerates some USB-serial adapters,
    # which kills the reader fd (EIO) — so re-attach right after; the
    # firmware banner lands ~600 ms after reset and is still caught.
    P=$(port "${2:-}")
    "$0" start >/dev/null 2>&1 || true
    python3 "$ESPTOOL" --chip esp32 --port "$P" \
      --before default_reset --after hard_reset chip_id >/dev/null 2>&1 || true
    "$0" start >/dev/null 2>&1 || true
    echo "board reset — follow with: tools/espmon.sh tail"
    ;;
  *)
    sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'
    ;;
esac
