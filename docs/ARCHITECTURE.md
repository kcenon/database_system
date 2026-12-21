---
doc_id: "DBS-ARCH-002"
doc_title: "Database System Architecture"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "ARCH"
---

# Database System Architecture

> **SSOT**: This document is the single source of truth for **Database System Architecture**.

> **Language:** **English** | [한국어](ARCHITECTURE.kr.md)

## Table of Contents

- [Overview](#overview)
- [Architecture Layers](#architecture-layers)
- [Core Components](#core-components)
  - [1. Database Abstraction Layer](#1-database-abstraction-layer)
  - [2. Connection Management and Pooling](#2-connection-management-and-pooling)
  - [3. Query Builders and Enterprise Modules](#3-query-builders-and-enterprise-modules)
- [Design Principles](#design-principles)
- [Thread Safety](#thread-safety)
- [Result Error Handling and Band Alignment](#result-error-handling-and-band-alignment)
- [Ecosystem Dependencies](#ecosystem-dependencies)
- [Build Configuration](#build-configuration)

## Overview

> **Cross-reference**:
> [API Reference](./API_REFERENCE.md) — `database_backend`, `database_manager`, `connection_pool`, `query_builder`, and ORM APIs
> [Benchmarks](./BENCHMARKS.md) — Connection pool, SQLite, and `async_executor` performance measurements
> [Backends Guide](./BACKENDS.md) — PostgreSQL, SQLite, MongoDB (experimental), and Redis (experimental) support matrix
> [Adapter Patterns](./ADAPTER_PATTERNS.md) — Zero-circular-dependency adapter pattern for optional dependencies
> [Connection Pool](./advanced/POOLING.md) — Local `connection_pool` design and usage (`#568`)

> **Ecosystem reference**:
> [common_system API](https://github.com/kcenon/common_system/blob/main/docs/API_REFERENCE.md) — `Result<T>`, `VoidResult`, and shared interfaces
> [thread_system Architecture](https://github.com/kcenon/thread_system/blob/main/docs/ARCHITECTURE.md) — Thread pools for `async_executor`
> [container_system API](https://github.com/kcenon/container_system/blob/main/docs/API_REFERENCE.md) — Binary/protocol data serialization
> [monitoring_system Architecture](https://github.com/kcenon/monitoring_system/blob/main/docs/ARCHITECTURE.md) — Metrics and health telemetry

`database_system` (v2.0.0) is a modular C++20 Data Access Layer (DAL) that provides unified access to multiple database backends under the canonical `kcenon::database` namespace (`<kcenon/database/...>`).

## Architecture Layers

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/dal-layered-architecture-dark.svg">
  <img src="assets/diagrams/dal-layered-architecture.svg" alt="database_system Layered DAL Architecture">
</picture>

## Core Components

### 1. Database Abstraction Layer

#### `core::database_backend` & `core::backend_base<Derived, Type>`
The Strategy-pattern pure virtual interface (`<kcenon/database/core/database_backend.h>`) and CRTP lifecycle base (`<kcenon/database/core/backend_base.h>`) implemented by every backend plugin:

```cpp
class database_backend {
public:
    virtual ~database_backend() = default;
    virtual database_types type() const = 0;
    virtual kcenon::common::VoidResult initialize(const connection_config& config) = 0;
    virtual kcenon::common::VoidResult shutdown() = 0;
    virtual bool is_initialized() const = 0;

    virtual kcenon::common::Result<database_result> select_query(const std::string& query_string) = 0;
    virtual kcenon::common::VoidResult execute_query(const std::string& query_string) = 0;
    [[nodiscard]] virtual kcenon::common::Result<database_result> select_prepared(
        const std::string& query, const std::vector<database_value>& params);
    [[nodiscard]] virtual kcenon::common::VoidResult execute_prepared(
        const std::string& query, const std::vector<database_value>& params);

    virtual kcenon::common::VoidResult begin_transaction() = 0;
    virtual kcenon::common::VoidResult commit_transaction() = 0;
    virtual kcenon::common::VoidResult rollback_transaction() = 0;
    virtual bool in_transaction() const = 0;
};
```

#### `core::backend_registry` & Backend Plugins
`backend_registry` (`<kcenon/database/core/backend_registry.h>`) provides thread-safe runtime factory lookup without conditional compilation in application code. The 4 active backends (`include/kcenon/database/backends/`) are:

| Backend | Class | Driver | Status |
|---------|-------|--------|--------|
| PostgreSQL | `backends::postgresql_backend` | `libpqxx` / `libpq` | Stable (`USE_POSTGRESQL=ON`) |
| SQLite | `backends::sqlite_backend` | `sqlite3` | Stable (`USE_SQLITE=OFF`) |
| MongoDB | `backends::mongodb_backend` | `mongo-cxx-driver` | Experimental (`USE_MONGODB=OFF`) |
| Redis | `backends::redis_backend` | `hiredis` | Experimental (`USE_REDIS=OFF`) |

> Note: Legacy `database_base`, `sqlite_manager`, `mongodb_manager`, `redis_manager`, `database_exception`, and MySQL support were removed (`#325`, `#418`).

### 2. Connection Management and Pooling

#### `database_manager` & `database_context` (Dependency Injection)
`database_manager` (`<kcenon/database/database_manager.h>`) accepts a `std::shared_ptr<database_context>` (`<kcenon/database/core/database_context.h>`) rather than a global singleton, enabling isolated instances and mockable subsystems (`performance_monitor`, `entity_manager`, `transaction_coordinator`, and security managers).

```cpp
auto context = std::make_shared<kcenon::database::database_context>();
auto db = std::make_shared<kcenon::database::database_manager>(context);
db->set_mode(kcenon::database::database_types::sqlite);
auto res = db->connect_result(":memory:");
```

#### `core::pool::connection_pool` (`#568`)
`kcenon::database::core::pool::connection_pool` (`<kcenon/database/core/connection_pool.h>`) provides bounded, thread-safe connection pooling across any `database_backend` implementation. Its constructor is private; instances are created via the static factory `pool::connection_pool::create()`:

```cpp
using namespace kcenon::database::core;

pool::pool_config cfg;
cfg.min_size = 2;
cfg.max_size = 8;
cfg.acquire_timeout = std::chrono::seconds(5);
cfg.validate_on_acquire = true;

auto pool = pool::connection_pool::create(
    cfg,
    [db_cfg]() {
        auto backend = backend_registry::instance().create("postgresql");
        if (!backend || backend->initialize(db_cfg).is_err()) {
            return std::unique_ptr<database_backend>{};
        }
        return backend;
    });

if (auto lease = pool->acquire(); lease.is_ok()) {
    auto rows = lease.value()->select_query("SELECT 1");
} // pooled_connection RAII handle returns backend on scope exit
```

Key design properties:
- **LIFO idle queue**: Returns most-recently-used connections first for cache warmth.
- **Lock-free factory I/O**: Releases the pool mutex while invoking `connection_factory`.
- **Broken connection recovery**: `pooled_connection::mark_broken()` or failed validation discards stale handles and creates replacements.
- **Timeout backpressure**: `acquire()` blocks up to `acquire_timeout` and returns `error_code::timeout` on exhaustion.

### 3. Query Builders and Enterprise Modules

- **Query Builders (`query_builder.h`, `query/immutable_query_builder.h`, `query_dialect.h`)**: Fluent mutable `query_builder` (with chained `set()` column accumulation `#647`) and thread-safe copy-on-write `immutable_query_builder` generating PostgreSQL, SQLite, MongoDB, and Redis dialects.
- **ORM Framework (`orm/entity.h`)**: Declarative `entity_base`, `ENTITY_TABLE`, `ENTITY_FIELD`, `ENTITY_METADATA`, and `field_metadata` / `entity_metadata` schema helpers.
- **Performance Monitoring (`monitoring/performance_monitor.h`, `monitoring/pool_metrics.h`)**: O(1) incremental query metrics recording, latency tracking, and configurable alerts.
- **Security Framework (`security/secure_connection.h`)**: OpenSSL 3.3+ TLS/SSL, AES-256-GCM credential encryption, PBKDF2-HMAC-SHA256 hashing, RBAC (`access_control`), and persistent audit logging (`audit_logger`).
- **Async Operations (`async/async_operations.h`)**: `async_executor` (using `kcenon::thread::typed_future_job` when `USE_THREAD_SYSTEM=ON` or `std::thread` fallback), `async_result<T>`, `database_awaitable<T>` coroutines, `stream_processor`, and `transaction_coordinator` (2PC / Saga).
- **Unified System (`integrated/unified_database_system.h`)**: Zero-config and `create_builder()` entry point orchestrating `database_coordinator`, `logger_adapter`, `monitoring_adapter`, and `thread_adapter`.

## Design Principles

1. **Strategy + CRTP + Factory**: `database_backend` interface + `backend_base<Derived, Type>` CRTP + `backend_registry` eliminate boilerplate and `#ifdef` branching in callers.
2. **Dependency Injection**: `database_context` avoids hidden global singletons across test and production instances.
3. **RAII & Move-Only Leases**: `pooled_connection`, `backend_base::shutdown_before_derived_destruction()`, and `smart_ptr` ownership prevent connection leaks.
4. **Zero-Circular-Dependency Adapters**: Optional `thread_system`, `monitoring_system`, `logger_system`, and `container_system` integrations sit behind abstract adapter backends with `fallback` and `null` implementations.

## Thread Safety

- **`core::backend_registry`**: Protected by internal `std::mutex` for thread-safe registration and creation.
- **`core::pool::connection_pool`**: All public methods (`acquire()`, `stats()`, `shutdown()`) are thread-safe (`std::mutex` + `std::condition_variable`); each move-only `pooled_connection` gives exclusive single-thread access to the leased backend.
- **`immutable_query_builder`**: All builder methods are `const` and return new instances without shared mutable state.
- **`query_builder` & `database_manager`**: Not shared across threads concurrently; allocate one instance per thread or lease connections from `connection_pool`.

## Result Error Handling and Band Alignment

All modern public APIs return `kcenon::common::Result<T>` or `kcenon::common::VoidResult` (`<kcenon/database/core/result.h>`). Error codes in `kcenon::database::error_code` map into `common_system`'s reserved `[-599, -500]` band (`connection_failed = -500`, `query_failed = -540`, `timeout = -542`, `invalid_state = -596`, `not_implemented = -597`, `invalid_argument = -598`, `unknown_error = -599`).

## Ecosystem Dependencies

`database_system` sits at **Tier 3** (Observability & Data) in the 14-repository kcenon ecosystem:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/ecosystem-self-dark.svg">
  <img src="assets/diagrams/ecosystem-self.svg" alt="kcenon Ecosystem Dependency Topology highlighting database_system">
</picture>

- **Tier 0 (Required)**: `common_system` (`Result<T>`, `IDatabase`, `ILogger`, `IMonitor`)
- **Tier 1 (Optional)**: `thread_system` (`async_executor` pool), `container_system` (protocol codecs)
- **Tier 2 (Optional)**: `logger_system` (via `common_system::GlobalLoggerRegistry`)
- **Tier 3 (Optional)**: `monitoring_system` (telemetry and health checks)
- **Tier 5-6 Consumers (Optional)**: `messaging_system`, `pacs_system`, `pacs_bridge`, `dicom_viewer`

## Build Configuration

Key CMake options (`cmake/options.cmake`):
- Backends: `USE_POSTGRESQL` (`ON`), `USE_SQLITE` (`OFF`), `USE_MONGODB` (`OFF`, experimental), `USE_REDIS` (`OFF`, experimental)
- Security: `USE_OPENSSL` (`ON`, OpenSSL >= 3.3.0)
- Ecosystem: `KCENON_WITH_COMMON_SYSTEM` (`ON`, required), `KCENON_WITH_THREAD_SYSTEM` (`ON`), `KCENON_WITH_MONITORING_SYSTEM` (`ON`), `KCENON_WITH_CONTAINER_SYSTEM` (`ON`)
- Compatibility: `DATABASE_DISABLE_LEGACY_HEADERS` (`OFF`; legacy `<database/...>` shims and `database::` alias retained in `2.0.0`, scheduled for removal in `3.0.0`)
