# Design Decisions

## Why a master plus datanodes

Separating metadata from chunk bytes keeps the control plane small and lets storage scale independently. The master is a single process in this mini system, which simplifies consistency: there is one authority for names, leases, and replica locations.

## Why fixed-size chunks

Chunking lets large files span nodes, makes replication operate on bounded units, and allows parallel replica writes. A 1 MiB default is large enough to amortize RPC overhead and small enough for a laptop demo. Tests shrink the chunk size so multi-chunk files stay cheap.

## Why client-driven replication

The client writes each replica itself instead of using a datanode pipeline. That is easier to reason about in a small codebase: the master chooses targets, the client fans out writes, and commit records whichever replicas succeeded. The tradeoff is extra client bandwidth, which is acceptable at this scale.

## Why leases instead of a global lock

Shared read leases allow concurrent readers. An exclusive write lease prevents torn layouts while a file is being replaced. Leases expire so a crashed client cannot pin a file forever.

## Why snapshot persistence

The master rewrites `metadata.db` after namespace mutations. Atomic rename keeps the snapshot consistent. A write-ahead log would reduce fsync cost, but a snapshot is enough for a mini cluster and is easy to inspect.

## Why CRC32

CRC32 is cheap, widely understood, and sufficient to detect accidental corruption on read and during re-replication. It is an integrity check, not a cryptographic hash.

## Why C++17 and no third-party runtime deps

The project builds with a compiler, CMake, and POSIX sockets. That keeps Docker and CI simple and makes the networking, threading, and storage paths visible.

## Placement policy

New replicas go to live datanodes with the lowest chunk counts. This is a simple load heuristic. Rack awareness is out of scope.

## Failure handling choices

- Reads prefer availability: any good replica can satisfy a read
- Writes succeed if at least one replica stores the chunk; the master later restores the replication factor
- Directory delete is refused if the directory is not empty
- Overwrite is implemented as replace: the old inode is removed and a new layout is written

## What this system does not try to be

This is a teaching-scale distributed file system. It does not provide master failover, POSIX mmap, snapshots, erasure coding, or WAN authentication. Those belong in a later iteration once the core data path is solid.
