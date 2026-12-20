---
doc_id: "DBS-ARCH-001"
doc_title: "Database System Architecture"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "ARCH"
---

# Database System Architecture

> **SSOT**: This document is the single source of truth for **Database System Architecture**.

> **Language:** [English](ARCHITECTURE.md) | **한국어**

## 목차

- [개요](#개요)
- [아키텍처 레이어](#아키텍처-레이어)
- [핵심 컴포넌트](#핵심-컴포넌트)
  - [1. Database Abstraction Layer](#1-database-abstraction-layer)
  - [2. 연결 관리 및 커넥션 풀링](#2-연결-관리-및-커넥션-풀링)
  - [3. 쿼리 빌더 및 엔터프라이즈 모듈](#3-쿼리-빌더-및-엔터프라이즈-모듈)
- [설계 원칙](#설계-원칙)
- [스레드 안전성](#스레드-안전성)
- [Result 기반 오류 처리 및 오류 코드 대역](#result-기반-오류-처리-및-오류-코드-대역)
- [에코시스템 의존성](#에코시스템-의존성)
- [빌드 구성](#빌드-구성)

## 개요

> **관련 문서**:
> [API Reference](./API_REFERENCE.kr.md) — `database_backend`, `database_manager`, `connection_pool`, `query_builder`, ORM API
> [Benchmarks](./BENCHMARKS.kr.md) — 커넥션 풀, SQLite, `async_executor` 성능 측정 결과
> [Backends Guide](./BACKENDS.md) — PostgreSQL, SQLite, MongoDB(실험적), Redis(실험적) 지원 매트릭스
> [Adapter Patterns](./ADAPTER_PATTERNS.md) — 선택적 의존성을 위한 순환 없는 어댑터 패턴
> [Connection Pool](./advanced/POOLING.md) — 로컬 `connection_pool` 설계 및 사용법 (`#568`)

> **에코시스템 참고**:
> [common_system API](https://github.com/kcenon/common_system/blob/main/docs/API_REFERENCE.md) — `Result<T>`, `VoidResult` 및 공통 인터페이스
> [thread_system Architecture](https://github.com/kcenon/thread_system/blob/main/docs/ARCHITECTURE.md) — `async_executor`용 스레드 풀
> [container_system API](https://github.com/kcenon/container_system/blob/main/docs/API_REFERENCE.md) — 바이너리/프로토콜 직렬화
> [monitoring_system Architecture](https://github.com/kcenon/monitoring_system/blob/main/docs/ARCHITECTURE.md) — 메트릭 및 헬스 텔레메트리

`database_system` (v2.0.0)은 표준 `kcenon::database` 네임스페이스(`<kcenon/database/...>`) 아래 다중 데이터베이스 백엔드에 대한 통합 접근을 제공하는 모듈식 C++20 데이터 접근 계층(DAL)입니다.

## 아키텍처 레이어

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/dal-layered-architecture-dark.svg">
  <img src="assets/diagrams/dal-layered-architecture.svg" alt="database_system 계층형 DAL 아키텍처">
</picture>

## 핵심 컴포넌트

### 1. Database Abstraction Layer

#### `core::database_backend` 및 `core::backend_base<Derived, Type>`
모든 백엔드 플러그인이 구현하는 Strategy 패턴 순수 가상 인터페이스(`<kcenon/database/core/database_backend.h>`)와 CRTP 생명주기 기반 클래스(`<kcenon/database/core/backend_base.h>`)입니다:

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

#### `core::backend_registry` 및 백엔드 플러그인
`backend_registry` (`<kcenon/database/core/backend_registry.h>`)는 애플리케이션 코드의 조건부 컴파일 없이 런타임에 백엔드를 선택할 수 있는 스레드 안전 팩토리를 제공합니다. 활성 백엔드 4종(`include/kcenon/database/backends/`)은 다음과 같습니다:

| 백엔드 | 클래스 | 드라이버 | 상태 |
|--------|--------|----------|------|
| PostgreSQL | `backends::postgresql_backend` | `libpqxx` / `libpq` | 안정화 (`USE_POSTGRESQL=ON`) |
| SQLite | `backends::sqlite_backend` | `sqlite3` | 안정화 (`USE_SQLITE=OFF`) |
| MongoDB | `backends::mongodb_backend` | `mongo-cxx-driver` | 실험적 (`USE_MONGODB=OFF`) |
| Redis | `backends::redis_backend` | `hiredis` | 실험적 (`USE_REDIS=OFF`) |

> 참고: 기존 `database_base`, `sqlite_manager`, `mongodb_manager`, `redis_manager`, `database_exception` 및 MySQL 지원은 제거되었습니다(`#325`, `#418`).

### 2. 연결 관리 및 커넥션 풀링

#### `database_manager` 및 `database_context` (의존성 주입)
`database_manager` (`<kcenon/database/database_manager.h>`)는 전역 싱글톤 대신 `std::shared_ptr<database_context>` (`<kcenon/database/core/database_context.h>`)를 주입받아 인스턴스 격리 및 서브시스템(`performance_monitor`, `entity_manager`, `transaction_coordinator`, 보안 매니저)의 테스트 용이성을 확보합니다.

```cpp
auto context = std::make_shared<kcenon::database::database_context>();
auto db = std::make_shared<kcenon::database::database_manager>(context);
db->set_mode(kcenon::database::database_types::sqlite);
auto res = db->connect_result(":memory:");
```

#### `core::pool::connection_pool` (`#568`)
`kcenon::database::core::pool::connection_pool` (`<kcenon/database/core/connection_pool.h>`)은 모든 `database_backend` 구현체에 대해 상한 크기를 가진 스레드 안전 로컬 커넥션 풀을 제공합니다. 생성자는 private이며 정적 팩토리 `pool::connection_pool::create()`로 생성합니다:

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
} // 스코프 종료 시 pooled_connection RAII 핸들이 자동으로 반납
```

주요 설계 특성:
- **LIFO 유휴 큐**: 최근 사용된 연결을 우선 재사용해 캐시 적중률을 높입니다.
- **잠금 외부 팩토리 호출**: `connection_factory` 실행 중에는 풀 뮤텍스를 해제하여 다른 호출자의 블로킹을 방지합니다.
- **손상 연결 복구**: `pooled_connection::mark_broken()` 또는 검증 실패 시 연결을 폐기하고 새 연결로 교체합니다.
- **타임아웃 백프레셔**: 풀이 가득 차면 `acquire_timeout`까지 대기 후 만료 시 `error_code::timeout`을 반환합니다.

### 3. 쿼리 빌더 및 엔터프라이즈 모듈

- **쿼리 빌더 (`query_builder.h`, `query/immutable_query_builder.h`, `query_dialect.h`)**: 가변 `query_builder`(체이닝 `set()` 컬럼 누적 `#647`)와 스레드 안전 copy-on-write `immutable_query_builder`가 PostgreSQL, SQLite, MongoDB, Redis 방언을 생성합니다.
- **ORM 프레임워크 (`orm/entity.h`)**: `entity_base`, `ENTITY_TABLE`, `ENTITY_FIELD`, `ENTITY_METADATA`, `field_metadata` / `entity_metadata` 스키마 생성을 지원합니다.
- **성능 모니터링 (`monitoring/performance_monitor.h`, `monitoring/pool_metrics.h`)**: O(1) 증분 메트릭 기록, 지연시간 추적 및 임계치 알림을 제공합니다.
- **보안 프레임워크 (`security/secure_connection.h`)**: OpenSSL 3.3+ TLS/SSL, AES-256-GCM 자격 증명 암호화, PBKDF2-HMAC-SHA256 해싱, RBAC(`access_control`) 및 감사 로깅(`audit_logger`)을 제공합니다.
- **비동기 연산 (`async/async_operations.h`)**: `async_executor`(`USE_THREAD_SYSTEM=ON` 시 `kcenon::thread::typed_future_job`, 미사용 시 `std::thread` 폴백), `async_result<T>`, `database_awaitable<T>` 코루틴, `stream_processor`, `transaction_coordinator`(2PC/Saga)를 제공합니다.
- **통합 시스템 (`integrated/unified_database_system.h`)**: `database_coordinator`, `logger_adapter`, `monitoring_adapter`, `thread_adapter`를 조합한 제로 구성 및 `create_builder()` 진입점을 제공합니다.

## 설계 원칙

1. **Strategy + CRTP + Factory**: `database_backend`, `backend_base<Derived, Type>`, `backend_registry` 조합으로 보일러플레이트와 호출자 `#ifdef` 분기를 제거합니다.
2. **의존성 주입(DI)**: `database_context`를 통해 전역 싱글톤 없이 테스트와 다중 인스턴스를 격리합니다.
3. **RAII 및 이동 전용 대여**: `pooled_connection`, `backend_base::shutdown_before_derived_destruction()`, 스마트 포인터 소유권으로 연결 누수를 방지합니다.
4. **순환 없는 어댑터**: 선택적 `thread_system`, `monitoring_system`, `logger_system`, `container_system` 연동을 추상 어댑터와 `fallback` / `null` 구현으로 격리합니다.

## 스레드 안전성

- **`core::backend_registry`**: 내부 `std::mutex`로 동시 등록/생성을 보호합니다.
- **`core::pool::connection_pool`**: 모든 공개 메서드(`acquire()`, `stats()`, `shutdown()`)는 스레드 안전(`std::mutex` + `std::condition_variable`)하며, 이동 전용 `pooled_connection`은 대여 기간 동안 단일 스레드 독점 접근을 보장합니다.
- **`immutable_query_builder`**: 모든 빌더 메서드가 `const`이며 가변 공유 상태 없이 새 인스턴스를 반환합니다.
- **`query_builder` 및 `database_manager`**: 동일 인스턴스에 대한 동시 공유는 스레드 안전하지 않으므로 스레드당 인스턴스 또는 `connection_pool`을 사용하세요.

## Result 기반 오류 처리 및 오류 코드 대역

모든 최신 공개 API는 `kcenon::common::Result<T>` 또는 `kcenon::common::VoidResult`를 반환합니다(`<kcenon/database/core/result.h>`). `kcenon::database::error_code` 값은 `common_system`의 예약 대역 `[-599, -500]`에 매핑됩니다(`connection_failed = -500`, `query_failed = -540`, `timeout = -542`, `invalid_state = -596`, `not_implemented = -597`, `invalid_argument = -598`, `unknown_error = -599`).

## 에코시스템 의존성

`database_system`은 14개 저장소 kcenon 에코시스템의 **Tier 3** (Observability & Data) 계층에 위치합니다:

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/ecosystem-self-dark.svg">
  <img src="assets/diagrams/ecosystem-self.svg" alt="database_system 중심 kcenon 에코시스템 의존성 토폴로지">
</picture>

- **Tier 0 (필수)**: `common_system` (`Result<T>`, `IDatabase`, `ILogger`, `IMonitor`)
- **Tier 1 (선택)**: `thread_system` (`async_executor` 풀), `container_system` (프로토콜 직렬화)
- **Tier 2 (선택)**: `logger_system` (`common_system::GlobalLoggerRegistry` 경유)
- **Tier 3 (선택)**: `monitoring_system` (텔레메트리 및 헬스 체크)
- **Tier 5-6 소비자 (선택)**: `messaging_system`, `pacs_system`, `pacs_bridge`, `dicom_viewer`

## 빌드 구성

주요 CMake 옵션(`cmake/options.cmake`):
- 백엔드: `USE_POSTGRESQL` (`ON`), `USE_SQLITE` (`OFF`), `USE_MONGODB` (`OFF`, 실험적), `USE_REDIS` (`OFF`, 실험적)
- 보안: `USE_OPENSSL` (`ON`, OpenSSL >= 3.3.0)
- 에코시스템: `KCENON_WITH_COMMON_SYSTEM` (`ON`, 필수), `KCENON_WITH_THREAD_SYSTEM` (`ON`), `KCENON_WITH_MONITORING_SYSTEM` (`ON`), `KCENON_WITH_CONTAINER_SYSTEM` (`ON`)
- 호환성: `DATABASE_DISABLE_LEGACY_HEADERS` (`OFF`; 구 `<database/...>` 쉼과 `database::` 별칭은 `2.0.0`에서 유지되며 `3.0.0`에서 제거 예정)
