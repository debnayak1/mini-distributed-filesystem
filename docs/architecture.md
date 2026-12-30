# Architecture

## Overview

The system follows a GFS/HDFS-style split between metadata and data:

```
                 +------------------+
                 |   mdfs client    |
                 +---------+--------+
                           |
              metadata RPCs|  chunk RPCs
                           |
         +-----------------+------------------+
         |                                    |
+--------v---------+               +----------v----------+
|   mdfs-master    |  heartbeats   |   mdfs-datanode x N |
|  namespace,      |<--------------|   chunk store       |
|  leases, replica |               |   CRC32 checks      |
|  placement       |-------------->|                     |
+------------------+  re-replicate +---------------------+
```

The master never stores file bytes. Clients ask the master where chunks live, then read or write those chunks directly on datanodes.

## Components

### Master (`mdfs-master`)

- Owns the hierarchical namespace (`/`, directories, files)
- Allocates file IDs and chunk IDs
- Tracks datanode membership through registration and heartbeats
- Places replicas on live datanodes with the fewest stored chunks
- Grants file leases: shared readers, exclusive writer
- Persists a metadata snapshot to `metadata.db`
- Runs a background loop that expires dead nodes and leases, then re-replicates under-replicated chunks

### DataNode (`mdfs-datanode`)

- Registers with the master and advertises a host/port
- Stores chunks as files under `data_dir/chunks/<prefix>/<chunk-id>`
- Serves `WriteChunk`, `ReadChunk`, `DeleteChunk`, `CopyChunk`, and `ListChunks`
- Verifies CRC32 on write and read
- Sends periodic heartbeats, including a chunk inventory every few intervals

### Client (`mdfs` / `libmdfs_client`)

Write path:

1. Open the file for write and obtain a lease plus chunk size
2. Split bytes into chunks
3. Ask the master to allocate each chunk and return replica locations
4. Write the chunk to all selected datanodes in parallel
5. Commit the chunk with size, checksum, and successful replica IDs
6. Close the file and release the lease

Read path:

1. Open the file for read
2. Fetch the committed chunk layout
3. Read each chunk from a replica, failing over on network or checksum errors
4. Close the file

## Storage model

| Item | Default |
| --- | --- |
| Chunk size | 1 MiB (tests use 64 KiB) |
| Replication factor | 3 |
| Heartbeat interval | 2 s |
| Heartbeat timeout | 8 s |
| Lease timeout | 30 s |

A file of size `S` uses `ceil(S / chunk_size)` chunks. The last chunk may be short. File size is the sum of committed chunk sizes.

## Protocol

All RPCs use a length-prefixed binary frame:

```
magic:u32 | version:u8 | opcode:u8 | flags:u16 | request_id:u64 | payload_len:u32 | payload
```

Integers are little-endian. Strings are `u32` length plus raw bytes. Status replies begin with `status:u16` and `message:string`.

Master opcodes cover membership, namespace operations, leases, allocation, commit, layout lookup, and cluster status. DataNode opcodes cover chunk IO and peer copy.

## Concurrency

- Master metadata is protected by a mutex; RPCs run on a thread pool
- DataNode chunk writes use atomic rename; the in-memory index is mutex-protected
- Clients may issue independent RPCs concurrently
- A file may have many readers or one writer; conflicting opens return `Conflict`
- Chunk replica writes from one client run in parallel threads

## Fault tolerance

- If a replica is unreachable, the client tries the remaining replicas
- A datanode that misses heartbeats is marked dead and removed from placement
- Committed chunks with fewer live replicas than the target are copied from a surviving replica to a new datanode
- Checksums catch silent corruption; a bad replica is skipped during read failover
