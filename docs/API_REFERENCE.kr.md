---
doc_id: "DBS-API-001"
doc_title: "Database System API Reference"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "API"
---

# Database System API Reference

> **SSOT**: This document is the single source of truth for **Database System API Reference**.

> **Language:** [English](API_REFERENCE.md) | **한국어**

표준 `kcenon::database` 네임스페이스(`<kcenon/database/...>`) 기준 `database_system` (v2.0.0) C++20 라이브러리의 API 레퍼런스입니다.

## 목차

- [핵심 클래스](#핵심-클래스)
  - [database_backend](#database_backend)
  - [backend_base](#backend_base)
  - [backend_registry](#backend_registry)
  - [database_context](#database_context)
- [Database Manager](#database-manager)
- [커넥션 풀링](#커넥션-풀링)
- [쿼리 빌더](#쿼리-빌더)
- [ORM 프레임워크](#orm-프레임워크)
- [성능 모니터링](#성능-모니터링)
- [보안 프레임워크](#보안-프레임워크)
- [비동기 작업](#비동기-작업)
- [데이터베이스 타입 및 값](#데이터베이스-타입-및-값)
- [오류 처리 및 Result 대역](#오류-처리-및-result-대역)
- [C++20 Concepts](#c20-concepts)
- [통합 데이터베이스 시스템](#통합-데이터베이스-시스템)
- [예제](#예제)

## 핵심 클래스

### `database_backend`

활성 백엔드 4종(`postgresql_backend`, `sqlite_backend`, 실험적 `mongodb_backend`, 실험적 `redis_backend`)이 모두 구현하는 순수 가상 인터페이스(`<kcenon/database/core/database_backend.h>`, `kcenon::database::core`)입니다.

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

`create()`, `type()`, `initialize()`, `shutdown()`, `is_initialized()`, `shutdown_before_derived_destruction()`을 제공하는 CRTP 기반 클래스(`<kcenon/database/core/backend_base.h>`)입니다.

### `backend_registry`

백엔드 이름(`"postgresql"`, `"sqlite"`, `"mongodb"`, `"redis"`)을 `backend_factory_fn`에 매핑하는 스레드 안전 싱글톤 팩토리(`<kcenon/database/core/backend_registry.h>`)입니다.

```cpp
using namespace kcenon::database::core;

auto backend = backend_registry::instance().create("postgresql");
auto available = available_backends();
```

### `database_context`

`performance_monitor`, `entity_manager`, `transaction_coordinator` 및 보안 매니저(`credential_manager`, `access_control`, `audit_logger`, `security_monitor`, `encryption_manager`)를 소유하는 의존성 주입(DI) 컨테이너(`<kcenon/database/core/database_context.h>`)입니다.

```cpp
auto context = std::make_shared<kcenon::database::database_context>();
auto perf = context->get_performance_monitor();
auto orm  = context->get_entity_manager();
```

## Database Manager

`database_context` DI를 통해 데이터베이스 연결과 `Result<T>` 기반 쿼리를 관리합니다(`<kcenon/database/database_manager.h>`).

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

### 사용 예제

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

## 커넥션 풀링

헤더: `<kcenon/database/core/connection_pool.h>`, 네임스페이스 `kcenon::database::core::pool` (`#568`).

`connection_pool`은 **private 생성자**를 가지며 반드시 `connection_pool::create(config, factory, validator = {})`로 생성해야 합니다. `acquire()` 호출 시 이동 전용 RAII 대여 핸들 `pooled_connection`을 반환합니다.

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

### 사용 예제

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
} // pooled_connection 소멸 시 백엔드를 유휴 큐에 자동 반납
```

## 쿼리 빌더

### `query_builder` (`<kcenon/database/query_builder.h>`)

PostgreSQL, SQLite, MongoDB, Redis 방언을 지원하는 이동 전용 범용 쿼리 빌더입니다:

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

// 체이닝된 set() 호출 간 컬럼 누적 지원 (#647)
auto upd = qb.update("users")
    .set("name", core::database_value{std::string("Bob")})
    .set("active", core::database_value{true})
    .where("id", "=", core::database_value{int64_t(1)})
    .build();
```

### `immutable_query_builder` (`<kcenon/database/query/immutable_query_builder.h>`)

모든 빌더 메서드가 `const`이며 새 인스턴스를 반환하는 스레드 안전 copy-on-write 쿼리 빌더입니다:

```cpp
#include <kcenon/database/query/immutable_query_builder.h>

const auto base = kcenon::database::immutable_query_builder("users")
    .select({"id", "name"})
    .where("active", "=", kcenon::database::core::database_value{true});

auto sql = base.order_by("name").limit(10).build();
```

## ORM 프레임워크

헤더: `<kcenon/database/orm/entity.h>`, 네임스페이스 `kcenon::database::orm`.

- `entity_base`, `field_metadata`, `entity_metadata`, `field_constraint` (`primary_key`, `auto_increment`, `not_null`, `unique`, `index`, `foreign_key`, `default_now`)
- 매크로: `ENTITY_TABLE(name)`, `ENTITY_FIELD(type, name, constraints)`, `ENTITY_METADATA()`
- SFINAE 트레이트: `is_entity_v<T>`, `is_field_type_v<T>`

엔티티 정의와 스키마 DDL 헬퍼는 [ORM_GUIDE.md](ORM_GUIDE.md)를 참조하세요.

## 성능 모니터링

헤더: `<kcenon/database/monitoring/performance_monitor.h>`, `<kcenon/database/monitoring/pool_metrics.h>`, 네임스페이스 `kcenon::database::monitoring`.

`database_context::get_performance_monitor()`를 통해 O(1) 증분 쿼리 메트릭, 지연시간 요약, 임계치 알림을 조회할 수 있습니다.

## 보안 프레임워크

헤더: `<kcenon/database/security/secure_connection.h>`, 네임스페이스 `kcenon::database::security`.

`database_context`를 통해 접근하는 보안 컴포넌트:
- `credential_manager` — AES-256-GCM 마스터 키 암호화 자격 증명 저장 및 PBKDF2-HMAC-SHA256 해싱
- `access_control` — RBAC 역할, 테이블별 권한 및 세션 생명주기 관리
- `audit_logger` — 영속적 보안 이벤트 로깅 및 보고
- `security_monitor` — 쿼리 패턴 분석 및 위협 알림
- `encryption_manager` — 컬럼/필드 단위 암호화 및 키 순환

## 비동기 작업

헤더: `<kcenon/database/async/async_operations.h>`, 네임스페이스 `kcenon::database::async`.

- `async_executor`: `USE_THREAD_SYSTEM=ON`일 때 `kcenon::thread::thread_pool` (`typed_future_job`)으로, 미사용 시 `std::thread` 폴백으로 `SubmittableTask` 작업을 실행합니다.
- `async_result<T>`: `get()`, `get_for()`, `is_ready()`, `wait_for()`, `then()`, `on_error()`.
- `async_database`: `execute_async()`, `select_async()`, `execute_batch_async()`, `select_batch_async()`, `begin_transaction_async()`, `commit_transaction_async()`, `rollback_transaction_async()`.
- `database_awaitable<T>`: C++20 코루틴 래퍼 (`HAS_COROUTINES` 정의 시 `execute_coro()`, `select_coro()`).
- `stream_processor` 및 `transaction_coordinator` / `saga_builder`: 실시간 이벤트 스트리밍 및 2PC/Saga 분산 트랜잭션 조정.

상세 사용법은 [guides/ASYNC_OPERATIONS.md](guides/ASYNC_OPERATIONS.md)를 참조하세요.

## 데이터베이스 타입 및 값

헤더: `<kcenon/database/database_types.h>` 및 `<kcenon/database/core/database_backend.h>`:

```cpp
namespace kcenon::database {

enum class database_types : uint8_t {
    none = 0,
    postgres = 1,
    sqlite = 3,
    oracle = 4,   // 열거형 자리표시자 (구현 없음)
    mongodb = 5,  // 실험적
    redis = 6     // 실험적
};

namespace core {
using database_value  = std::variant<std::string, int64_t, double, bool, std::nullptr_t>;
using database_row    = std::map<std::string, database_value>;
using database_result = std::vector<database_row>;
}

} // namespace kcenon::database
```

## 오류 처리 및 Result 대역

헤더: `<kcenon/database/core/result.h>`, 네임스페이스 `kcenon::database`:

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

0이 아닌 모든 오류 코드는 `common_system` 예약 `DatabaseSystem` 대역 `[-599, -500]`에 정렬됩니다 (`#600`).

## C++20 Concepts

헤더: `<kcenon/database/core/concepts.h>`, 네임스페이스 `kcenon::database::concepts`:

- **호출 가능**: `Invocable`, `VoidCallable`, `ReturnsResult`, `Predicate`, `NoexceptCallable`, `DelayedCallable`, `AsyncCallable`
- **데이터베이스**: `QueryCallback<F, ResultType>`, `ErrorHandler<F>`, `BackendFactory<F>` (및 구형 호환용 `ConnectionFactory<F>`, `ConnectionWrapper<T>`)
- **스트림 및 트랜잭션**: `StreamEventHandler<F, EventType>`, `StreamEventFilter<F, EventType>`, `TransactionAction<F>`, `CompensationAction<F>`
- **풀 및 태스크**: `PooledResource<T>`, `SubmittableTask<F, Args...>`, `VoidTask<F, Args...>`

## 통합 데이터베이스 시스템

헤더: `<kcenon/database/integrated/unified_database_system.h>`, 네임스페이스 `kcenon::database::integrated`.

`unified_database_system`은 제로 구성 및 빌더(`create_builder().build() -> Result<std::unique_ptr<unified_database_system>>`)를 통해 동기/비동기 쿼리, 트랜잭션, 헬스 체크, 메트릭을 통합 제공합니다. 자세한 내용은 [guides/UNIFIED_SYSTEM.md](guides/UNIFIED_SYSTEM.md)를 참조하세요.

## 예제

실행 가능한 예제는 `examples/` 아래에 있습니다:
- [examples/basic_connection.cpp](../examples/basic_connection.cpp)
- [examples/connection_pool_demo.cpp](../examples/connection_pool_demo.cpp)
- [examples/query_builder_usage.cpp](../examples/query_builder_usage.cpp)
- [examples/transaction_management.cpp](../examples/transaction_management.cpp)
- [examples/error_handling.cpp](../examples/error_handling.cpp)
- [examples/orm_entity_demo.cpp](../examples/orm_entity_demo.cpp)

구 호환성 쉼(`<database/...>`, `namespace database`, `v3.0.0` 제거 예정)은 [BACKENDS.md](BACKENDS.md) 및 [migration/legacy_api.md](migration/legacy_api.md)를, 릴리스 이력은 [CHANGELOG.md](../CHANGELOG.md)를 참조하세요.
