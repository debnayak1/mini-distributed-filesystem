# Mini Distributed File System

A compact client-server distributed file system written in C++17. Files are split into chunks, metadata is managed by a master server, chunk data is stored on datanodes, and each chunk is replicated for fault tolerance.

## Features

- Client-server architecture with a metadata master and multiple datanodes
- Chunk-based storage with configurable chunk size
- Namespace and metadata management (files, directories, layouts, leases)
- Replication and read failover, plus background re-replication
- Concurrent client connections and mixed file operations
- Node failure simulation, replication, and recovery
- Throughput, latency, and concurrent-client benchmarks
- Memory and CPU utilization sampling
- CRC32 integrity checks on every chunk
- CLI, integration tests, benchmarks, Docker, and CI

## Layout

```
Mini-distributed-filesystem/
├── README.md
├── docs/
├── src/
├── include/
├── tests/
├── benchmarks/
├── docker/
├── scripts/
├── .github/workflows/
├── Dockerfile
├── docker-compose.yml
├── CMakeLists.txt
└── LICENSE
```

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Binaries:

- `build/mdfs-master` — metadata server
- `build/mdfs-datanode` — chunk storage server
- `build/mdfs` — client CLI
- `build/benchmarks/mdfs-bench` — throughput, latency, and concurrency benchmark

## Quick start

```bash
./scripts/start_cluster.sh
./build/mdfs mkdir /demo
echo "hello distributed fs" | ./build/mdfs write /demo/hello.txt
./build/mdfs cat /demo/hello.txt
./build/mdfs ls /demo
./build/mdfs status
./scripts/stop_cluster.sh
```

Default endpoints: master `127.0.0.1:9000`, datanodes `9101`, `9102`, `9103`.

## Client commands

```bash
./build/mdfs --master 127.0.0.1:9000 put ./local.bin /remote.bin
./build/mdfs get /remote.bin ./local.bin
./build/mdfs cat /remote.bin
./build/mdfs ls /
./build/mdfs mkdir /data
./build/mdfs rm /data/old.bin
./build/mdfs stat /remote.bin
./build/mdfs layout /remote.bin
./build/mdfs status
```

## Tests, failure simulation, and benchmarks

```bash
ctest --test-dir build --output-on-failure

DATANODES=4 ./scripts/start_cluster.sh
./scripts/simulate_node_failure.sh
./scripts/simulate_recovery.sh
./scripts/run_benchmarks.sh
./scripts/stop_cluster.sh
```

## Docker

```bash
docker compose up --build
docker compose exec master /usr/local/bin/mdfs --master master:9000 status
```

## Documentation

- [Architecture](docs/architecture.md)
- [Design decisions](docs/design-decisions.md)
- [Performance analysis](docs/performance-analysis.md)
- [Testing and benchmarks](docs/testing.md)

## License

MIT. See [LICENSE](LICENSE).
