# database_system

## Overview

Modern C++20 database abstraction layer (DAL) providing unified access to multiple
database backends. Eliminates vendor lock-in through a type-safe, backend-agnostic
interface with zero-configuration setup and RAII-based resource management.

## Architecture

```
include/kcenon/database/
  core/           - database_backend interface, CRTP backend_base, backend_registry,
                    database_context, connection_pool, concepts, Result<T>
  backends/       - postgresql_backend, sqlite_backend, mongodb_backend, redis_backend
  query/          - immutable_query_builder (thread-safe, functional style)
  query_builder/  - condition_builder, join_builder, sql_dialect, value_formatter
  orm/            - entity.h (ENTITY_TABLE, ENTITY_FIELD macros)
  integrated/     - unified_database_system (zero-config entry point), coordinator, adapters
  async/          - async_operations (async_executor, async_database, stream_processor)
  monitoring/     - performance_monitor, pool_metrics
  security/       - secure_connection (TLS/SSL, RBAC, audit logger)
  protocol/       - database_protocol, serialization
  adapters/       - common_system_database_adapter, thread_pool_adapter
  config/         - feature_flags
  di/             - service_registration
  utils/          - helper utilities
```

Key abstractions:
- `database_backend` — Pure virtual interface (Strategy pattern); all backends implement it
- `backend_base<Derived, Type>` — CRTP base eliminating ~150 lines of boilerplate per backend
- `backend_registry` — Factory pattern for runtime backend selection (no `#ifdef`)
- `core::pool::connection_pool` — Bounded thread-safe pool with RAII `pooled_connection` leases (`#568`), constructed via `pool::connection_pool::create(...)`
- `database_manager` — DI-based manager taking `std::shared_ptr<database_context>`
- `unified_database_system` — Zero-config entry point with builder pattern (`create_builder()`)
- `immutable_query_builder` — Thread-safe query construction (functional/immutable style)
- `entity_base` with `ENTITY_TABLE()` / `ENTITY_FIELD()` macros — C++20 concepts-based ORM

## Build & Test

```bash
# Using build scripts
./scripts/dependency.sh   # Install ecosystem deps
./scripts/build.sh        # Build

# Manual CMake
cmake -B build -DCMAKE_BUILD_TYPE=Release -DUSE_POSTGRESQL=ON
cmake --build build
cd build && ctest --output-on-failure
```

Key CMake options:
- `USE_POSTGRESQL` (ON), `USE_SQLITE` (OFF), `USE_MONGODB` (OFF), `USE_REDIS` (OFF)
- `USE_OPENSSL` (ON) — OpenSSL TLS and cryptography for `secure_connection`
- `USE_UNIT_TEST` (ON) — Google Test + Google Mock
- `DATABASE_BUILD_BENCHMARKS` (OFF) — Google Benchmark suite
- `DATABASE_BUILD_INTEGRATION_TESTS` (ON)
- `KCENON_WITH_COMMON_SYSTEM` (ON, required)
- `KCENON_WITH_THREAD_SYSTEM` / `USE_THREAD_SYSTEM` (ON),
  `KCENON_WITH_MONITORING_SYSTEM` / `USE_MONITORING_SYSTEM` (ON),
  `KCENON_WITH_CONTAINER_SYSTEM` / `USE_CONTAINER_SYSTEM` (ON)
- `DATABASE_DISABLE_LEGACY_HEADERS` (OFF) — legacy `<database/...>` shims retained in `2.0.0`, scheduled for removal in `3.0.0`

Presets: `default`, `debug`, `release`, `full` (all backends), `asan`, `tsan`, `ubsan`, `ci`, `vcpkg`

CI: Multi-platform (Ubuntu GCC/Clang, macOS, Windows MSVC), coverage, static analysis,
sanitizers, benchmarks, integration tests, CVE scan, SBOM.

## Key Patterns

- **Multi-backend abstraction** — `database_backend` interface + `backend_registry` factory +
  CRTP `backend_base<>`. Four backends: postgresql, sqlite, mongodb, redis (MySQL removed in `#418`)
- **Connection pooling (`#568`)** — `kcenon::database::core::pool::connection_pool` has a private
  constructor and is created via `pool::connection_pool::create(pool_config, factory, validator)`
- **ORM macros** — `ENTITY_TABLE()`, `ENTITY_FIELD()`, `ENTITY_METADATA()` with C++20 concepts;
  supports primary_key, auto_increment, not_null, unique, default_value constraints
- **Query builders** — Mutable `query_builder` and thread-safe `immutable_query_builder`;
  both support SQL and NoSQL
- **Result type** — All APIs return `kcenon::common::Result<T>` or `VoidResult` (`[-599, -500]` error band)
- **C++20 concepts** — Extensive: `QueryCallback`, `ErrorHandler`, `BackendFactory`, `SubmittableTask`, etc.
- **Adapter pattern** — Backend-agnostic adapters for logging, monitoring, threading with fallbacks

## Ecosystem Position

**Tier 3** — Observability & Data layer in the ecosystem hierarchy.

```
common_system      (Tier 0) [required]
thread_system      (Tier 1) [optional]
container_system   (Tier 1) [optional]
logger_system      (Tier 2) [optional]
monitoring_system  (Tier 3) [optional]
database_system    (Tier 3)  <-- this project
```

Consumed optionally by `messaging_system`, `pacs_system`, `pacs_bridge`, and `dicom_viewer`.

## Dependencies

**Required**: `kcenon-common-system`, C++20, CMake 3.20+ (Zero-Asio since `#643`)
**Optional ecosystem**: `thread_system`, `logger_system`, `container_system`, `monitoring_system`
**Security (default ON)**: OpenSSL >= 3.3.0 (`vcpkg.json` override `3.4.1`)
**Backend-specific (vcpkg)**: libpqxx 7.9.2 (PostgreSQL), sqlite3 3.45.0+, mongo-cxx-driver 3.8.0+, hiredis 1.2.0+
**Dev/test**: Google Test 1.17.0, Google Benchmark 1.9.5

## Known Constraints

- Platform: Linux, macOS, Windows; UWP/Xbox excluded
- ProxyMode is stub-only (server-side pooling via future `database_server` not available)
- Local connection pooling is implemented in `include/kcenon/database/core/connection_pool.h` via `pool::connection_pool::create()` (`#568`); it is backend-agnostic and not yet wired automatically into `unified_database_system`
- MongoDB and Redis backends are experimental (disabled by default, limited test coverage)
- Oracle backend: enum value exists (`database_types::oracle`) with no implementation
- C++20 modules optional (`DATABASE_BUILD_MODULES`, CMake 3.28+), not default
- `snake_case` enforced by clang-tidy; private members use `_` suffix

## Documentation & Branching Conventions

- **Diagrams**: Active Markdown docs use declarative Light/Dark SVG pairs under `docs/assets/diagrams/`. Do not embed Mermaid blocks in active docs.
- **Doc checks**: Run `python3 scripts/readme_lint.py README.md README.kr.md` and `common_system` `diagram-gen lint` / `doc_audit`.
- **Branching**: Feature PRs squash-merge into `develop`; `develop` promotes to `main` via merge commit (`gh pr merge --merge`). Never direct-push to `main` or `develop`.
