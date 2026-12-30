#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build}"
DATA="${DATA_DIR:-$ROOT/data}"
MASTER="${MASTER:-127.0.0.1:9000}"
SAMPLE_SECS="${SAMPLE_SECS:-0.5}"
OUT="${OUT:-$DATA/bench}"

BENCH="$BUILD/mdfs-bench"
if [[ ! -x "$BENCH" ]]; then
  BENCH="$BUILD/benchmarks/mdfs-bench"
fi
if [[ ! -x "$BENCH" ]]; then
  echo "build the project first" >&2
  exit 1
fi

mkdir -p "$OUT"
SAMPLES="$OUT/resources.csv"
echo "ts,role,pid,cpu_pct,rss_kb" >"$SAMPLES"

sample_once() {
  local role="$1"
  local pidfile="$2"
  [[ -f "$pidfile" ]] || return 0
  local pid
  pid="$(cat "$pidfile")"
  kill -0 "$pid" 2>/dev/null || return 0
  local line cpu rss
  line="$(ps -p "$pid" -o pcpu= -o rss= | awk '{print $1, $2}')"
  cpu="$(echo "$line" | awk '{print $1}')"
  rss="$(echo "$line" | awk '{print $2}')"
  echo "$(date +%s),$role,$pid,$cpu,$rss" >>"$SAMPLES"
}

SAMPLER_PID=""
start_sampler() {
  (
    while true; do
      sample_once master "$DATA/pids/master.pid"
      for f in "$DATA/pids"/dn*.pid; do
        [[ -e "$f" ]] || continue
        sample_once "$(basename "$f" .pid)" "$f"
      done
      sleep "$SAMPLE_SECS"
    done
  ) &
  SAMPLER_PID=$!
}

stop_sampler() {
  if [[ -n "$SAMPLER_PID" ]]; then
    kill "$SAMPLER_PID" 2>/dev/null || true
    wait "$SAMPLER_PID" 2>/dev/null || true
  fi
}

summarize_resources() {
  echo
  echo "== memory and CPU utilization =="
  awk -F, 'NR>1 {
    role=$2; cpu=$4+0; rss=$5+0;
    n[role]++; cpu_sum[role]+=cpu; rss_sum[role]+=rss;
    if (cpu>cpu_max[role]) cpu_max[role]=cpu;
    if (rss>rss_max[role]) rss_max[role]=rss;
  }
  END {
    printf "%-10s %10s %10s %10s %10s\n", "role", "cpu_avg%", "cpu_max%", "rss_avgKB", "rss_maxKB";
    for (role in n) {
      printf "%-10s %10.2f %10.2f %10.0f %10.0f\n", role, cpu_sum[role]/n[role], cpu_max[role], rss_sum[role]/n[role], rss_max[role];
    }
  }' "$SAMPLES"
  echo "raw samples: $SAMPLES"
}

STARTED=0
if [[ ! -f "$DATA/pids/master.pid" ]] || ! kill -0 "$(cat "$DATA/pids/master.pid")" 2>/dev/null; then
  "$ROOT/scripts/start_cluster.sh"
  STARTED=1
  sleep 1
fi

trap 'stop_sampler; if [[ "$STARTED" == 1 ]]; then "$ROOT/scripts/stop_cluster.sh"; fi' EXIT

start_sampler
echo "== throughput =="
"$BENCH" --master "$MASTER" --mode throughput --size-kb 1024 --files 8 | tee "$OUT/throughput.txt"
echo "== latency =="
"$BENCH" --master "$MASTER" --mode latency --latency-kb 4 --ops 30 | tee "$OUT/latency.txt"
echo "== concurrent clients =="
"$BENCH" --master "$MASTER" --mode concurrent --size-kb 64 --files 16 --clients 8 | tee "$OUT/concurrent.txt"
stop_sampler
summarize_resources | tee "$OUT/resources.txt"
