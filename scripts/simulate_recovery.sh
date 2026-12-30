#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build}"
MASTER="${MASTER:-127.0.0.1:9000}"

if [[ ! -x "$BUILD/mdfs" ]]; then
  echo "build the project first" >&2
  exit 1
fi

echo "== write file with replication =="
"$BUILD/mdfs" --master "$MASTER" mkdir /recovery || true
python3 - <<'PY' | "$BUILD/mdfs" --master "$MASTER" write /recovery/data.bin
import sys
sys.stdout.buffer.write(b"R" * 200000)
PY
"$BUILD/mdfs" --master "$MASTER" layout /recovery/data.bin

echo "== start a 4-node cluster before running this script if you want spare capacity =="
echo "== kill datanode 1 to force under-replication =="
DATA="${DATA_DIR:-$ROOT/data}"
if [[ -f "$DATA/pids/dn1.pid" ]]; then
  kill "$(cat "$DATA/pids/dn1.pid")" || true
  rm -f "$DATA/pids/dn1.pid"
fi

echo "== waiting for failure detection and re-replication =="
sleep 12
"$BUILD/mdfs" --master "$MASTER" status
"$BUILD/mdfs" --master "$MASTER" layout /recovery/data.bin
"$BUILD/mdfs" --master "$MASTER" get /recovery/data.bin /tmp/mdfs-recovery.bin
echo "recovery check complete: /tmp/mdfs-recovery.bin"
