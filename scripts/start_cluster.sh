#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build}"
DATA="${DATA_DIR:-$ROOT/data}"
MASTER_PORT="${MASTER_PORT:-9000}"
REPLICATION="${REPLICATION:-3}"
CHUNK_SIZE="${CHUNK_SIZE:-1048576}"
DATANODES="${DATANODES:-3}"

if [[ ! -x "$BUILD/mdfs-master" ]]; then
  echo "binaries not found in $BUILD; build the project first" >&2
  exit 1
fi

mkdir -p "$DATA/master" "$DATA/logs" "$DATA/pids"

"$BUILD/mdfs-master" --host 127.0.0.1 --port "$MASTER_PORT" --data "$DATA/master" \
  --replication "$REPLICATION" --chunk-size "$CHUNK_SIZE" \
  >"$DATA/logs/master.log" 2>&1 &
echo $! >"$DATA/pids/master.pid"

sleep 0.3

for i in $(seq 1 "$DATANODES"); do
  port=$((9100 + i))
  mkdir -p "$DATA/dn$i"
  "$BUILD/mdfs-datanode" --host 127.0.0.1 --advertise 127.0.0.1 --port "$port" \
    --master "127.0.0.1:$MASTER_PORT" --data "$DATA/dn$i" --id "$i" \
    >"$DATA/logs/dn$i.log" 2>&1 &
  echo $! >"$DATA/pids/dn$i.pid"
done

echo "$DATANODES" >"$DATA/pids/datanode_count"
echo "cluster started: master 127.0.0.1:$MASTER_PORT, datanodes=$DATANODES"
echo "logs: $DATA/logs"
