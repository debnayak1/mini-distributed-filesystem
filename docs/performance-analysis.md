# Performance Analysis

## What dominates latency

A small write pays for several round trips:

1. Open / lease grant on the master
2. AllocateChunk per chunk
3. Parallel WriteChunk RPCs to each replica
4. CommitChunk per chunk
5. Close

A small read pays for Open, GetFileLayout, one ReadChunk per chunk (with failover if needed), and Close.

For large files, chunk transfer bandwidth dominates. Metadata cost grows with chunk count, not file count alone.

## Expected behavior

| Workload | Bottleneck | Notes |
| --- | --- | --- |
| 4 KiB write | RPC latency | Replication factor multiplies datanode work, but replica writes run in parallel |
| Multi-MiB sequential write | Disk + TCP | Client sends the same chunk to R nodes |
| Sequential read | Disk + TCP | Client reads one replica per chunk |
| Concurrent reads of different files | Thread pools | Master and datanodes accept many connections |
| Concurrent writes of different files | Placement + disk | Leases do not conflict across files |
| Concurrent writes of one file | Lease conflict | One writer at a time by design |

## Replication cost

With replication factor `R`, a write of `B` bytes moves about `R * B` bytes onto the network from the client. Reads move about `B` bytes unless failover retries extra replicas. Background re-replication copies `B` bytes between datanodes and does not involve the client.

## Chunk size tradeoff

- Smaller chunks: more metadata RPCs, better parallelism, less wasted tail capacity
- Larger chunks: fewer RPCs, higher per-request memory, longer recovery copies

The default 1 MiB chunk is a compromise for local disks and loopback networking. Use `--chunk-size` on the master to experiment.

## How to measure

Start a cluster, then run the benchmark suite:

```bash
./scripts/run_benchmarks.sh
```

That script records:

- sequential throughput for writes and reads
- small-file latency percentiles (p50/p95/p99)
- concurrent client throughput and ops/s
- master and datanode CPU percent and RSS

You can also run modes separately:

```bash
./scripts/start_cluster.sh
./build/benchmarks/mdfs-bench --master 127.0.0.1:9000 --mode throughput --size-kb 1024 --files 8
./build/benchmarks/mdfs-bench --master 127.0.0.1:9000 --mode latency --latency-kb 4 --ops 30
./build/benchmarks/mdfs-bench --master 127.0.0.1:9000 --mode concurrent --clients 8 --files 16 --size-kb 64
./scripts/stop_cluster.sh
```

On loopback, expect metadata overhead to show up on tiny files and memcpy/disk to show up on large files. Latency p99 is the useful number for small RPC-heavy operations; MiB/s is the useful number for large sequential transfers.

## Known limits

- The client currently buffers a whole file in memory for `put`/`get`
- Each RPC opens a short-lived TCP connection, which is simple but not optimal
- Metadata snapshots rewrite the full namespace on mutation
- The master is a single process and a single lock domain

These limits are intentional for a mini implementation. Connection pooling, streaming IO, and a metadata WAL are the first optimizations if throughput becomes the goal.

## Interpreting benchmark numbers

Loopback numbers measure software overhead more than disk. Compare runs on the same machine. A healthy run should show:

- Reads faster than writes, because writes replicate
- Throughput rising with file size until CPU or disk saturates
- Concurrent multi-file workloads using more of the datanode thread pool than a single stream
