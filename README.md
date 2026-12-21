[![CI](https://github.com/kcenon/database_system/actions/workflows/ci.yml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/ci.yml)
[![Code Coverage](https://github.com/kcenon/database_system/actions/workflows/coverage.yml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/coverage.yml)
[![Static Analysis](https://github.com/kcenon/database_system/actions/workflows/static-analysis.yml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/static-analysis.yml)
[![Documentation](https://github.com/kcenon/database_system/actions/workflows/build-Doxygen.yaml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/build-Doxygen.yaml)

# Database System

**Status: active** | **Version:** `2.0.0` (breaking error-code remapping `#600`, Decision D3; prior release: [v1.0.0](https://github.com/kcenon/database_system/releases/tag/v1.0.0))

> **Language:** **English** | [한국어](README.kr.md)

## Overview

`database_system` is a C++20 multi-backend Data Access Layer (DAL) library in the [kcenon](https://github.com/kcenon) ecosystem. It provides a unified `Result<T>` API across PostgreSQL and SQLite (plus experimental MongoDB and Redis backends), a fluent SQL `query_builder`, lightweight ORM helpers, OpenSSL-backed TLS support (`USE_OPENSSL=ON`), and a bounded thread-safe local `connection_pool` with RAII `pooled_connection` leases (`#568`, `#646`).

Backend support levels and CMake-vs-vcpkg defaults are documented in [docs/BACKENDS.md](docs/BACKENDS.md); benchmarks and baseline performance evidence live in [docs/BENCHMARKS.md](docs/BENCHMARKS.md) and [docs/performance/BASELINE.md](docs/performance/BASELINE.md).

## Key Features

- **Multi-Backend Support**: PostgreSQL (`USE_POSTGRESQL=ON`), SQLite (`USE_SQLITE=OFF`), plus experimental MongoDB (`USE_MONGODB=OFF`) and Redis (`USE_REDIS=OFF`) backends (see [docs/BACKENDS.md](docs/BACKENDS.md)).
- **Local Thread-Safe `connection_pool`**: Bounded pool (`min_size`/`max_size`), acquisition timeout backpressure, automatic replacement of broken connections, and move-only RAII `pooled_connection` leases (`<kcenon/database/core/connection_pool.h>`, created via `pool::connection_pool::create()`).
- **`Result<T>` Error Handling**: `connect_result()`, `select_query_result()`, `execute_query_result()`, and `disconnect_result()` returning `kcenon::common::Result<T>` / `VoidResult`.
- **Fluent `query_builder` & ORM**: Parameterized query construction across SQL dialects with chained `set()` column accumulation (`#647`) and entity mapping (`docs/ORM_GUIDE.md`).
- **Zero-Asio & Security**: Unused Asio dependency removed (`#643`); OpenSSL 3.x TLS support and SQL query fuzzing harnesses (`BUILD_FUZZERS=ON`).

## Quick Start

### Requirements

| Dependency | Version | Required | Notes |
|------------|---------|----------|-------|
| C++20 Compiler | GCC 11+ / Clang 14+ / Apple Clang 15+ / MSVC 2022+ | Yes | Verified on Ubuntu 24.04, macOS 15, Windows 2022 |
| CMake | 3.20+ | Yes | `3.28+` for optional `DATABASE_BUILD_MODULES` |
| [common_system](https://github.com/kcenon/common_system) | latest | Yes | Required (`Result<T>`, interfaces, error codes) |
| OpenSSL | 3.3+ | Optional | Enabled by default (`USE_OPENSSL=ON`, vcpkg `3.4.1`) |
| libpq / SQLite3 | system or vcpkg | Backend-dependent | PostgreSQL enabled by default |

### Installation via vcpkg

Configure the [kcenon vcpkg registry](https://github.com/kcenon/vcpkg-registry) in `vcpkg-configuration.json`, then install:

```bash
vcpkg install kcenon-database-system
# Or with SQLite support:
vcpkg install "kcenon-database-system[sqlite]"
```

In your `CMakeLists.txt` (works identically with `find_package`, `FetchContent`, or `add_subdirectory`):

```cmake
find_package(database_system CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE database_system::database_system)
```

### Building from Source

```bash
git clone https://github.com/kcenon/database_system.git
cd database_system
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DUSE_SQLITE=ON -DUSE_POSTGRESQL=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Basic Usage Example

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

    auto create_res = db->execute_query_result(
        "CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT);");
    if (create_res.is_ok()) {
        auto rows = db->select_query_result("SELECT id, name FROM users;");
        if (rows.is_ok()) {
            std::cout << "Rows: " << rows.value().size() << "\n";
        }
    }

    (void)db->disconnect_result();
    return 0;
}
```

### Local Connection Pool Example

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
    [db_cfg]() {
        auto backend = backend_registry::instance().create("sqlite");
        if (!backend || backend->initialize(db_cfg).is_err()) {
            return std::unique_ptr<database_backend>{};
        }
        return backend;
    });

if (auto lease = pool->acquire(); lease.is_ok()) {
    auto rows = lease.value()->select_query("SELECT 1");
    (void)rows;
} // Connection automatically returned to pool
```

## Build Options

| Option | Default | Description |
|--------|---------|-------------|
| `KCENON_WITH_COMMON_SYSTEM` | `ON` | Required `common_system` integration |
| `KCENON_WITH_THREAD_SYSTEM` | `ON` | Optional `thread_system` async executor (graceful fallback if absent) |
| `KCENON_WITH_MONITORING_SYSTEM` | `ON` | Optional `monitoring_system` metrics (graceful fallback if absent) |
| `KCENON_WITH_CONTAINER_SYSTEM` | `ON` | Optional `container_system` serialization (graceful fallback if absent) |
| `USE_POSTGRESQL` | `ON` | Enable PostgreSQL backend |
| `USE_SQLITE` | `OFF` | Enable SQLite backend |
| `USE_MONGODB` | `OFF` | Enable MongoDB backend (experimental) |
| `USE_REDIS` | `OFF` | Enable Redis backend (experimental) |
| `USE_OPENSSL` | `ON` | Enable OpenSSL TLS and cryptography |
| `USE_UNIT_TEST` | `ON` | Build unit tests |
| `DATABASE_BUILD_INTEGRATION_TESTS` | `ON` | Build integration tests |
| `DATABASE_BUILD_BENCHMARKS` | `OFF` | Build benchmark targets |
| `BUILD_FUZZERS` | `OFF` | Build libFuzzer harnesses (requires Clang) |
| `DATABASE_DISABLE_LEGACY_HEADERS` | `OFF` | Skip installing deprecated `<database/...>` shims |

Use canonical `<kcenon/database/...>` headers and `kcenon::database` namespace; legacy `<database/...>` shims and `namespace database` alias are retained in `2.0.0` and scheduled for removal in `v3.0.0`.

## Ecosystem Integration

`database_system` sits at **Tier 3** of the 14-repository kcenon C++20 ecosystem. It requires `common_system` (Tier 0) and optionally integrates `thread_system`, `container_system`, `logger_system`, and `monitoring_system`. Downstream optional consumers include `pacs_system` and `pacs_bridge`.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/diagrams/ecosystem-self-dark.svg">
  <img src="docs/assets/diagrams/ecosystem-self.svg" alt="kcenon Ecosystem Dependency Topology highlighting database_system">
</picture>

See [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md) for the dependency matrix and [kcenon Ecosystem Overview](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md) for the full 14-repository catalog.

## Documentation

| Document | Description |
|----------|-------------|
| [Getting Started](docs/GETTING_STARTED.md) | Setup, build options, and first connection |
| [Backends Matrix](docs/BACKENDS.md) | Backend support tiers and CMake-vs-vcpkg defaults |
| [Architecture](docs/ARCHITECTURE.md) | Core DAL architecture and connection pooling |
| [API Reference](docs/API_REFERENCE.md) | `database_manager`, `connection_pool`, and `query_builder` APIs |
| [ORM Guide](docs/ORM_GUIDE.md) | Entity mapping and type-safe query builders |
| [Benchmarks](docs/BENCHMARKS.md) | Reproducible benchmark suites and measured results |
| [Performance Baseline](docs/performance/BASELINE.md) | Measured baseline metrics and Tier 3 / P0-P3 results |
| [SOUP Compliance](docs/SOUP.md) | IEC 62304 third-party software provenance |
| [Changelog](CHANGELOG.md) | Release history and `v2.0.0` breaking-change notes |
| [Documentation Index](docs/README.md) | Full documentation registry |

## Contributing & License

Contributions are welcome via Pull Request; see [docs/contributing/CONTRIBUTING.md](docs/contributing/CONTRIBUTING.md) and [GitHub Issues](https://github.com/kcenon/database_system/issues).

Licensed under the Apache-2.0 WITH LLVM-exception license — see [LICENSE](LICENSE) for details.
