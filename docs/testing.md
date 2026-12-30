# Testing and Benchmarks

This project covers the operational areas below with automated tests, failure scripts, and benchmarks.

## Concurrent client connections

`tests/test_concurrent.cpp` opens many independent client sessions at once. Each client writes, stats, and reads its own file while other clients do the same. A second test issues concurrent readers against one shared file.

## Multiple file operations

`tests/test_file_ops.cpp` exercises mkdir, put, list, stat, get, overwrite, ranged write, and delete across several directories. A mixed concurrent workload then reads, creates, lists, and deletes files in parallel.

## Node failure simulation

`tests/test_failure.cpp` writes a replicated file, kills a datanode that holds a replica, then reads the file and writes a new file. After the heartbeat timeout, cluster status reports the node as dead.

Manual run:

```bash
DATANODES=3 ./scripts/start_cluster.sh
./scripts/simulate_node_failure.sh
./scripts/stop_cluster.sh
```

## Replication and recovery

The recovery test starts four datanodes with replication factor 3, confirms each chunk has three live replicas, kills one replica holder, waits for detection, and checks that the master restores the replica count onto the spare node.

Manual run:

```bash
DATANODES=4 ./scripts/start_cluster.sh
./scripts/simulate_recovery.sh
./scripts/stop_cluster.sh
```

## Throughput and latency benchmarks

`mdfs-bench` reports:

- sequential write/read throughput in MiB/s
- per-operation write/read latency with min, avg, p50, p95, p99, and max
- concurrent client throughput and ops/s

```bash
./scripts/start_cluster.sh
./build/benchmarks/mdfs-bench --master 127.0.0.1:9000 --mode all
./scripts/stop_cluster.sh
```

## Memory and CPU utilization

`scripts/run_benchmarks.sh` samples master and datanode `%CPU` and RSS while the throughput, latency, and concurrent benchmarks run, then prints average and peak utilization.

```bash
./scripts/run_benchmarks.sh
```

Results are written under `data/bench/`.
