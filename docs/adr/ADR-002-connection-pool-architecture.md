---
doc_id: "DBS-ADR-002"
doc_title: "ADR-002: Connection Pool Architecture"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Accepted"
project: "database_system"
category: "ADR"
---

# ADR-002: Connection Pool Architecture

> **UPDATED (`#568`, v2.0.0)**: After the temporary Phase 4.3 removal in anticipation of `ProxyMode` (which remains stub-only), local thread-safe connection pooling was implemented in `include/kcenon/database/core/connection_pool.h` and `src/core/connection_pool.cpp` as `kcenon::database::core::pool::connection_pool` (`pool::connection_pool::create()` + RAII `pooled_connection` lease). See [docs/advanced/POOLING.md](../advanced/POOLING.md) for current usage and [CHANGELOG](../../CHANGELOG.md) for history.

> **SSOT**: This document is the single source of truth for **ADR-002: Connection Pool Architecture**.

| Field | Value |
|-------|-------|
| Status | Accepted (re-implemented in `#568` via `core::pool::connection_pool`) |
| Date | 2025-04-01 (updated 2026-12-20) |
| Decision Makers | kcenon ecosystem maintainers |

## Context

Database connections are expensive to establish (TCP handshake, authentication,
SSL negotiation). Creating a new connection per query is unacceptable for
high-throughput applications like pacs_system, which processes concurrent DICOM
operations.

database_system needs connection management that:
1. Reuses connections across queries to amortize setup cost.
2. Supports concurrent access from multiple threads safely.
3. Provides backpressure when all connections are in use.
4. Handles stale connections gracefully (network timeout, server restart).

## Decision

**Implement a thread-safe connection pool with RAII-based connection leasing**
for `database_backend` instances (`kcenon::database::core::pool::connection_pool` in `#568`; explicit wiring into `unified_database_system` is tracked separately).

Design (`<kcenon/database/core/connection_pool.h>`):
1. **Pool management** — Pre-warms `min_size` connections in `pool::connection_pool::create()` and grows lazily up to `max_size` on demand.
2. **RAII leasing** — Move-only `pooled_connection` guard that returns the backend to the LIFO idle queue on destruction, preventing leaks.
3. **Health checking** — Optional `validate_on_acquire` check (default `backend.is_initialized()`) and `pooled_connection::mark_broken()`; broken or invalid backends are discarded and replaced.
4. **Backpressure** — When all connections are active, `acquire()` blocks up to `acquire_timeout`, returning `error_code::timeout` on expiry.

```cpp
using namespace kcenon::database::core;

pool::pool_config cfg;
cfg.min_size = 2;
cfg.max_size = 16;
cfg.acquire_timeout = std::chrono::seconds(5);

auto pool = pool::connection_pool::create(
    cfg,
    [db_cfg]() -> std::unique_ptr<database_backend> {
        auto backend = backend_registry::instance().create("postgresql");
        if (!backend || backend->initialize(db_cfg).is_err()) {
            return nullptr;
        }
        return backend;
    });

if (auto lease = pool->acquire(); lease.is_ok()) {
    auto result = lease.value()->select_query("SELECT 1");
} // Connection automatically returned to pool on scope exit
```

## Alternatives Considered

### Single Shared Connection with Mutex

- **Pros**: Simplest implementation, no pool management.
- **Cons**: Serializes all database access through one connection. Throughput
  bottleneck for concurrent applications.

### Connection-Per-Thread (Thread-Local)

- **Pros**: No contention, thread-safe by design.
- **Cons**: Connection count tied to thread count. Thread pools with many
  workers would create excessive connections. No sharing between threads
  with different activity levels.

### External Pool Library (pgBouncer, etc.)

- **Pros**: Battle-tested, supports advanced features (transaction pooling,
  connection routing).
- **Cons**: External process dependency complicates deployment. Only works
  for PostgreSQL. The ecosystem needs a backend-agnostic solution.

## Consequences

### Positive

- **Connection reuse**: Amortizes connection setup cost across queries.
  Measured 10-50x throughput improvement for short queries.
- **RAII safety**: Connection leaking is impossible with the `pool_connection`
  guard. Connections are always returned, even on exception.
- **Adaptive sizing**: Pool grows from `min_connections` to `max_connections`
  based on demand, balancing resource usage and throughput.
- **Backend-agnostic**: The pool works with all backends (PostgreSQL, SQLite,
  MongoDB, Redis) through the `database_backend` interface.

### Negative

- **Memory overhead**: Idle connections consume server-side resources. Mitigated
  by `idle_timeout` which closes connections unused for the configured duration.
- **Complexity**: Pool management (growth, shrinkage, health checking, timeout)
  adds significant complexity over simple connection management.
- **Configuration burden**: Users must tune `min_connections`, `max_connections`,
  and `idle_timeout` for their workload. Defaults work for moderate loads but
  may need adjustment for high-throughput scenarios.
