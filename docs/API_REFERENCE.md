---
doc_id: "DBS-API-002"
doc_title: "Database System API Reference"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "API"
---

# Database System API Reference

> **SSOT**: This document is the single source of truth for **Database System API Reference**.

> **Language:** **English** | [한국어](API_REFERENCE.kr.md)

Complete API reference for the `database_system` (v2.0.0) C++20 library under the canonical `kcenon::database` namespace (`<kcenon/database/...>`).

## Table of Contents

- [Core Classes](#core-classes)
  - [database_backend](#database_backend)
  - [backend_base](#backend_base)
  - [backend_registry](#backend_registry)
  - [database_context](#database_context)
- [Database Manager](#database-manager)
- [Connection Pooling](#connection-pooling)
- [Query Builders](#query-builders)
- [ORM Framework](#orm-framework)
- [Performance Monitoring](#performance-monitoring)
- [Security Framework](#security-framework)
- [Async Operations](#async-operations)
- [Database Types and Values](#database-types-and-values)
- [Error Handling and Result Band](#error-handling-and-result-band)
- [C++20 Concepts](#c20-concepts)
- [Unified Database System](#unified-database-system)
- [Examples](#examples)

## Core Classes

### `database_backend`

Pure virtual interface (`<kcenon/database/core/database_backend.h>`, namespace `kcenon::database::core`) implemented by all 4 active backends (`postgresql_backend`, `sqlite_backend`, experimental `mongodb_backend`, and experimental `redis_backend`).

```cpp
namespace kcenon::database::core {

struct connection_config {
    std::string host;
    uint16_t port = 0;
    std::string database;
    std::string username;
    std::string password;
    std::map<std::string, std::string> options;

    static connection_config from_string(const std::string& connect_string);
};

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

    virtual std::string last_error() const = 0;
    virtual std::map<std::string, std::string> connection_info() const = 0;
};

} // namespace kcenon::database::core
```

### `backend_base`

CRTP base class (`<kcenon/database/core/backend_base.h>`) providing `create()`, `type()`, `initialize()`, `shutdown()`, `is_initialized()`, and `shutdown_before_derived_destruction()`.

### `backend_registry`

Thread-safe singleton factory (`<kcenon/database/core/backend_registry.h>`) mapping backend names (`"postgresql"`, `"sqlite"`, `"mongodb"`, `"redis"`) to `backend_factory_fn`.

```cpp
using namespace kcenon::database::core;

auto backend = backend_registry::instance().create("postgresql");
auto available = available_backends(); // convenience wrapper
```

### `database_context`

Dependency injection container (`<kcenon/database/core/database_context.h>`) owning `performance_monitor`, `entity_manager`, `transaction_coordinator`, and security managers (`credential_manager`, `access_control`, `audit_logger`, `security_monitor`, `encryption_manager`).

```cpp
auto context = std::make_shared<kcenon::database::database_context>();
auto perf = context->get_performance_monitor();
auto orm  = context->get_entity_manager();
```

## Database Manager

Class for managing a database connection and executing `Result<T>` queries via DI (`<kcenon/database/database_manager.h>`).

```cpp
namespace kcenon::database {

class database_manager {
public:
    explicit database_manager(std::shared_ptr<database_context> context);
    virtual ~database_manager();

    bool set_mode(const database_types& database_type);
    database_types database_type();

    query_builder create_query_builder();
    query_builder create_query_builder(database_types db_type);

    kcenon::common::VoidResult connect_result(const std::string& connect_string);
    kcenon::common::VoidResult disconnect_result();
    kcenon::common::VoidResult create_query_result(const std::string& query_string);
    kcenon::common::Result<core::database_result> select_query_result(const std::string& query_string);
    kcenon::common::VoidResult execute_query_result(const std::string& query_string);

    kcenon::common::VoidResult begin_transaction();
    kcenon::common::VoidResult commit_transaction();
    kcenon::common::VoidResult rollback_transaction();
    bool in_transaction() const;

    std::string last_error() const;
    std::map<std::string, std::string> connection_info() const;
};

} // namespace kcenon::database
```

### Usage Example

```cpp
#include <kcenon/database/core/database_context.h>
#include <kcenon/database/database_manager.h>

#include <iostream>
#include <memory>

using namespace kcenon::database;

int main() {
    auto context = std::make_shared<database_context>();
    auto db = std::make_shared<database_manager>(context);

    db->set_mode(database_types::sqlite);
    if (auto conn = db->connect_result(":memory:"); conn.is_err()) {
        std::cerr << "Connect failed: " << conn.error().message << "\n";
        return 1;
    }

    (void)db->execute_query_result("CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT);");
    (void)db->execute_query_result("INSERT INTO users (name) VALUES ('Alice');");

    if (auto rows = db->select_query_result("SELECT id, name FROM users;"); rows.is_ok()) {
        std::cout << "Rows: " << rows.value().size() << "\n";
    }

    (void)db->disconnect_result();
    return 0;
}
```

## Connection Pooling

Header: `<kcenon/database/core/connection_pool.h>`, namespace `kcenon::database::core::pool` (`#568`).

`connection_pool` has a **private constructor** and must be created via `connection_pool::create(config, factory, validator = {})`. It returns move-only `pooled_connection` RAII lease handles via `acquire()`.

```cpp
namespace kcenon::database::core::pool {

struct pool_config {
    std::size_t min_size = 1;
    std::size_t max_size = 8;
    std::chrono::milliseconds acquire_timeout = std::chrono::milliseconds(5000);
    bool validate_on_acquire = true;
};

using connection_factory   = std::function<std::unique_ptr<database_backend>()>;
using connection_validator = std::function<bool(database_backend&)>;

struct pool_statistics {
    std::size_t total_connections = 0;
    std::size_t idle_connections = 0;
    std::size_t active_connections = 0;
    std::size_t waiters = 0;
    std::uint64_t total_acquires = 0;
    std::uint64_t acquire_timeouts = 0;
    std::uint64_t failed_creations = 0;
    std::uint64_t replaced_connections = 0;
};

class pooled_connection {
public:
    database_backend* operator->() const noexcept;
    database_backend& operator*() const noexcept;
    database_backend* get() const noexcept;
    [[nodiscard]] bool valid() const noexcept;
    explicit operator bool() const noexcept;
    void mark_broken() noexcept;
    void release() noexcept;
};

class connection_pool : public std::enable_shared_from_this<connection_pool> {
public:
    static std::shared_ptr<connection_pool> create(
        pool_config config,
        connection_factory factory,
        connection_validator validator = {});

    [[nodiscard]] Result<pooled_connection> acquire();
    [[nodiscard]] Result<pooled_connection> acquire(std::chrono::milliseconds timeout);
    pool_statistics stats() const;
    void shutdown();
    [[nodiscard]] bool is_shut_down() const;
    const pool_config& config() const noexcept;
};

} // namespace kcenon::database::core::pool
```

### Usage Example

```cpp
#include <kcenon/database/core/backend_registry.h>
#include <kcenon/database/core/connection_pool.h>

using namespace kcenon::database::core;

pool::pool_config cfg;
cfg.min_size = 2;
cfg.max_size = 8;
cfg.acquire_timeout = std::chrono::seconds(5);

connection_config db_cfg;
db_cfg.database = ":memory:";

auto pool = pool::connection_pool::create(
    cfg,
    [db_cfg]() -> std::unique_ptr<database_backend> {
        auto backend = backend_registry::instance().create("sqlite");
        if (!backend || backend->initialize(db_cfg).is_err()) {
            return nullptr;
        }
        return backend;
    });

if (auto lease = pool->acquire(); lease.is_ok()) {
    auto rows = lease.value()->select_query("SELECT 1");
    (void)rows;
} // pooled_connection automatically returns backend to idle queue
```

## Query Builders

### `query_builder` (`<kcenon/database/query_builder.h>`)

Move-only universal dialect query builder supporting PostgreSQL, SQLite, MongoDB, and Redis:

```cpp
using namespace kcenon::database;

query_builder qb(database_types::postgres);
auto sql = qb.select({"id", "name", "email"})
    .from("users")
    .where("active", "=", core::database_value{true})
    .join("orders", "users.id = orders.user_id", join_type::left)
    .order_by("name", sort_order::asc)
    .group_by("department")
    .having("COUNT(*) > 5")
    .limit(10)
    .offset(20)
    .build();

// Chained set() accumulates columns across calls (#647)
auto upd = qb.update("users")
    .set("name", core::database_value{std::string("Bob")})
    .set("active", core::database_value{true})
    .where("id", "=", core::database_value{int64_t(1)})
    .build();
```

### `immutable_query_builder` (`<kcenon/database/query/immutable_query_builder.h>`)

Thread-safe, copy-on-write query builder whose methods are `const`-qualified and return new builder instances:

```cpp
#include <kcenon/database/query/immutable_query_builder.h>

const auto base = kcenon::database::immutable_query_builder("users")
    .select({"id", "name"})
    .where("active", "=", kcenon::database::core::database_value{true});

auto sql = base.order_by("name").limit(10).build();
```

## ORM Framework

Header: `<kcenon/database/orm/entity.h>`, namespace `kcenon::database::orm`.

- `entity_base`, `field_metadata`, `entity_metadata`, `field_constraint` (`primary_key`, `auto_increment`, `not_null`, `unique`, `index`, `foreign_key`, `default_now`)
- Macros: `ENTITY_TABLE(name)`, `ENTITY_FIELD(type, name, constraints)`, `ENTITY_METADATA()`
- SFINAE traits: `is_entity_v<T>`, `is_field_type_v<T>`

See [ORM_GUIDE.md](ORM_GUIDE.md) for entity definitions and schema DDL helpers.

## Performance Monitoring

Headers: `<kcenon/database/monitoring/performance_monitor.h>`, `<kcenon/database/monitoring/pool_metrics.h>`, namespace `kcenon::database::monitoring`.

Access `performance_monitor` via `database_context::get_performance_monitor()` for O(1) incremental query metrics, latency summaries, and alert thresholds.

## Security Framework

Header: `<kcenon/database/security/secure_connection.h>`, namespace `kcenon::database::security`.

Accessed via `database_context`:
- `credential_manager` — AES-256-GCM master-key encrypted credentials and PBKDF2-HMAC-SHA256 hashing
- `access_control` — RBAC roles, per-table permissions, and session lifecycle
- `audit_logger` — Persistent security event logging and tamper-evident reporting
- `security_monitor` — Query pattern analysis and threat alerts
- `encryption_manager` — Column/field encryption and key rotation

## Async Operations

Header: `<kcenon/database/async/async_operations.h>`, namespace `kcenon::database::async`.

- `async_executor`: Executes `SubmittableTask` callables on `kcenon::thread::thread_pool` (`typed_future_job` when `USE_THREAD_SYSTEM=ON`) or `std::thread` fallback (`USE_THREAD_SYSTEM=OFF`).
- `async_result<T>`: `get()`, `get_for()`, `is_ready()`, `wait_for()`, `then()`, `on_error()`.
- `async_database`: `execute_async()`, `select_async()`, `execute_batch_async()`, `select_batch_async()`, `begin_transaction_async()`, `commit_transaction_async()`, `rollback_transaction_async()`.
- `database_awaitable<T>`: C++20 coroutine wrapper (`execute_coro()`, `select_coro()` when `HAS_COROUTINES` is defined).
- `stream_processor` & `transaction_coordinator` / `saga_builder`: Event streaming and distributed 2PC / Saga coordination.

See [guides/ASYNC_OPERATIONS.md](guides/ASYNC_OPERATIONS.md) for detailed usage.

## Database Types and Values

Headers: `<kcenon/database/database_types.h>` and `<kcenon/database/core/database_backend.h>`:

```cpp
namespace kcenon::database {

enum class database_types : uint8_t {
    none = 0,
    postgres = 1,
    sqlite = 3,
    oracle = 4,   // Enum placeholder only (no implementation)
    mongodb = 5,  // Experimental
    redis = 6     // Experimental
};

namespace core {
using database_value  = std::variant<std::string, int64_t, double, bool, std::nullptr_t>;
using database_row    = std::map<std::string, database_value>;
using database_result = std::vector<database_row>;
}

} // namespace kcenon::database
```

## Error Handling and Result Band

Header: `<kcenon/database/core/result.h>`, namespace `kcenon::database`:

```cpp
template<typename T>
using Result = kcenon::common::Result<T>;
using VoidResult = kcenon::common::VoidResult;
using error_info = kcenon::common::error_info;

enum class error_code {
    success = 0,
    connection_failed = -500, // common::error::codes::database_system::connection_failed
    query_failed      = -540, // common::error::codes::database_system::query_failed
    timeout           = -542, // common::error::codes::database_system::query_timeout
    invalid_state     = -596,
    not_implemented   = -597,
    invalid_argument  = -598,
    unknown_error     = -599
};
```

All non-zero error codes align to `common_system`'s reserved `[-599, -500]` `DatabaseSystem` category band (`#600`).

## C++20 Concepts

Header: `<kcenon/database/core/concepts.h>`, namespace `kcenon::database::concepts`:

- **Callable**: `Invocable`, `VoidCallable`, `ReturnsResult`, `Predicate`, `NoexceptCallable`, `DelayedCallable`, `AsyncCallable`
- **Database**: `QueryCallback<F, ResultType>`, `ErrorHandler<F>`, `BackendFactory<F>` (and legacy `ConnectionFactory<F>`, `ConnectionWrapper<T>`)
- **Stream & Transaction**: `StreamEventHandler<F, EventType>`, `StreamEventFilter<F, EventType>`, `TransactionAction<F>`, `CompensationAction<F>`
- **Pool & Task**: `PooledResource<T>`, `SubmittableTask<F, Args...>`, `VoidTask<F, Args...>`

## Unified Database System

Header: `<kcenon/database/integrated/unified_database_system.h>`, namespace `kcenon::database::integrated`.

`unified_database_system` provides zero-configuration and builder (`create_builder().build() -> Result<std::unique_ptr<unified_database_system>>`) access to synchronous queries, async execution, transactions, health checks, and metrics. See [guides/UNIFIED_SYSTEM.md](guides/UNIFIED_SYSTEM.md).

## Examples

Runnable examples are maintained under `examples/`:
- [examples/basic_connection.cpp](../examples/basic_connection.cpp)
- [examples/connection_pool_demo.cpp](../examples/connection_pool_demo.cpp)
- [examples/query_builder_usage.cpp](../examples/query_builder_usage.cpp)
- [examples/transaction_management.cpp](../examples/transaction_management.cpp)
- [examples/error_handling.cpp](../examples/error_handling.cpp)
- [examples/orm_entity_demo.cpp](../examples/orm_entity_demo.cpp)

For legacy compatibility shims (`<database/...>`, `namespace database`, deprecated until `v3.0.0`), see [BACKENDS.md](BACKENDS.md) and [migration/legacy_api.md](migration/legacy_api.md). For release history, see [CHANGELOG.md](../CHANGELOG.md).
