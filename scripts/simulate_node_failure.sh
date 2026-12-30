#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build}"
DATA="${DATA_DIR:-$ROOT/data}"
MASTER="${MASTER:-127.0.0.1:9000}"
VICTIM="${VICTIM:-1}"

if [[ ! -x "$BUILD/mdfs" ]]; then
  echo "build the project first" >&2
  exit 1
fi

echo "== cluster status before failure =="
"$BUILD/mdfs" --master "$MASTER" status

echo "== write replicated file =="
"$BUILD/mdfs" --master "$MASTER" mkdir /failure || true
echo "survive-node-failure" | "$BUILD/mdfs" --master "$MASTER" write /failure/ha.txt
"$BUILD/mdfs" --master "$MASTER" layout /failure/ha.txt

if [[ ! -f "$DATA/pids/dn${VICTIM}.pid" ]]; then
  echo "missing pid file for datanode $VICTIM" >&2
  exit 1
fi

pid="$(cat "$DATA/pids/dn${VICTIM}.pid")"
echo "== simulating failure of datanode $VICTIM pid=$pid =="
kill "$pid"
rm -f "$DATA/pids/dn${VICTIM}.pid"

echo "== immediate read after failure =="
"$BUILD/mdfs" --master "$MASTER" cat /failure/ha.txt
echo
echo "write-after-failure" | "$BUILD/mdfs" --master "$MASTER" write /failure/after.txt
"$BUILD/mdfs" --master "$MASTER" cat /failure/after.txt
echo

echo "== waiting for heartbeat timeout =="
sleep 9
"$BUILD/mdfs" --master "$MASTER" status
"$BUILD/mdfs" --master "$MASTER" layout /failure/ha.txt
echo "node failure simulation complete"
