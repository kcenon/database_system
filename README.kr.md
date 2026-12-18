[![CI](https://github.com/kcenon/database_system/actions/workflows/ci.yml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/ci.yml)
[![Code Coverage](https://github.com/kcenon/database_system/actions/workflows/coverage.yml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/coverage.yml)
[![Static Analysis](https://github.com/kcenon/database_system/actions/workflows/static-analysis.yml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/static-analysis.yml)
[![codecov](https://codecov.io/gh/kcenon/database_system/branch/main/graph/badge.svg)](https://codecov.io/gh/kcenon/database_system)
[![Documentation](https://github.com/kcenon/database_system/actions/workflows/build-Doxygen.yaml/badge.svg)](https://github.com/kcenon/database_system/actions/workflows/build-Doxygen.yaml)
[![License](https://img.shields.io/github/license/kcenon/database_system)](LICENSE)

# Database System

**Status: active** | **Version:** `2.0.0` (호환성 변경 오류 코드 재매핑 `#600`, Decision D3; 이전 릴리스: [v1.0.0](https://github.com/kcenon/database_system/releases/tag/v1.0.0))

> **Language:** [English](README.md) | **한국어**

## 개요

`database_system`은 [kcenon](https://github.com/kcenon) 에코시스템의 C++20 다중 백엔드 데이터 접근 계층(DAL) 라이브러리입니다. PostgreSQL 및 SQLite(실험적 MongoDB/Redis 백엔드 포함)용 통합 `Result<T>` API, 플루언트 SQL `query_builder`, 경량 ORM 헬퍼, OpenSSL 기반 TLS(`USE_OPENSSL=ON`), 그리고 RAII `pooled_connection` 대여 핸들을 갖춘 스레드 안전 로컬 `connection_pool`(`#568`, `#646`)을 제공합니다.

백엔드별 지원 수준과 CMake/vcpkg 기본값 차이는 [docs/BACKENDS.md](docs/BACKENDS.md)에서, 벤치마크와 측정 방법론은 [docs/BENCHMARKS.kr.md](docs/BENCHMARKS.kr.md)에서 관리합니다.

## 주요 기능

- **다중 백엔드 지원**: PostgreSQL(`USE_POSTGRESQL=ON`), SQLite(`USE_SQLITE=OFF`) 및 실험적 MongoDB(`USE_MONGODB=OFF`)/Redis(`USE_REDIS=OFF`) 백엔드([docs/BACKENDS.md](docs/BACKENDS.md) 참조).
- **로컬 스레드 안전 `connection_pool`**: 상한 크기(`min_size`/`max_size`), 획득 타임아웃 백프레셔, 끊어진 연결 자동 교체 및 이동 전용 RAII `pooled_connection` 핸들(`<kcenon/database/core/connection_pool.h>`).
- **`Result<T>` 기반 오류 처리**: `kcenon::common::Result<T>` / `VoidResult`를 반환하는 `connect_result()`, `select_query_result()`, `execute_query_result()`, `disconnect_result()`.
- **플루언트 `query_builder` 및 ORM**: SQL 방언별 파라미터화 쿼리 빌더(체이닝 `set()` 컬럼 누적 `#647`) 및 엔티티 매핑([docs/ORM_GUIDE.md](docs/ORM_GUIDE.md)).
- **Zero-Asio 및 보안**: 미사용 Asio 의존성 제거(`#643`), OpenSSL 3.x TLS 지원 및 SQL 쿼리 퍼징 타깃(`BUILD_FUZZERS=ON`).

## 빠른 시작

### 요구사항

| 의존성 | 버전 | 필수 | 비고 |
|--------|------|------|------|
| C++20 컴파일러 | GCC 11+ / Clang 14+ / Apple Clang 15+ / MSVC 2022+ | 예 | Ubuntu 24.04, macOS 15, Windows 2022 검증 |
| CMake | 3.20+ | 예 | 빌드 시스템 |
| [common_system](https://github.com/kcenon/common_system) | latest | 예 | 필수 (`Result<T>`, 인터페이스, 오류 코드) |
| OpenSSL | 3.x | 선택 | 기본 활성화 (`USE_OPENSSL=ON`) |
| libpq / SQLite3 | 시스템 또는 vcpkg | 백엔드별 | PostgreSQL 기본 활성화 |

### vcpkg 설치

`vcpkg-configuration.json`에 [kcenon vcpkg registry](https://github.com/kcenon/vcpkg-registry)를 설정한 뒤 설치합니다:

```bash
vcpkg install kcenon-database-system
# SQLite 지원 포함 설치:
vcpkg install "kcenon-database-system[sqlite]"
```

`CMakeLists.txt` 연동 (`find_package`, `FetchContent`, `add_subdirectory` 모두 동일):

```cmake
find_package(database_system CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE database_system::database_system)
```

### 소스 빌드

```bash
git clone https://github.com/kcenon/database_system.git
cd database_system
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DUSE_SQLITE=ON -DUSE_POSTGRESQL=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### 기본 사용 예제

```cpp
#include <kcenon/database/database_manager.h>

#include <iostream>

using namespace kcenon::database;

int main() {
    auto& db = database_manager::handle();
    db.set_mode(database_types::sqlite);

    if (auto conn = db.connect_result(":memory:"); conn.is_err()) {
        std::cerr << "Connect failed: " << conn.error().message << "\n";
        return 1;
    }

    auto create_res = db.execute_query_result(
        "CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT);");
    if (create_res.is_ok()) {
        auto rows = db.select_query_result("SELECT id, name FROM users;");
        if (rows.is_ok()) {
            std::cout << "Rows: " << rows.value().size() << "\n";
        }
    }

    (void)db.disconnect_result();
    return 0;
}
```

### 로컬 커넥션 풀 예제

```cpp
#include <kcenon/database/core/backend_registry.h>
#include <kcenon/database/core/connection_pool.h>

using namespace kcenon::database::core;

pool::pool_config cfg;
cfg.min_size = 2;
cfg.max_size = 8;
cfg.acquire_timeout = std::chrono::seconds(5);

auto pool = std::make_shared<pool::connection_pool>(
    cfg,
    [config]() {
        auto backend = backend_registry::instance().create("postgresql");
        if (!backend || backend->initialize(config).is_err()) {
            return std::unique_ptr<database_backend>{};
        }
        return backend;
    });

if (auto lease = pool->acquire(); lease.is_ok()) {
    auto rows = lease.value()->select_query("SELECT 1");
    (void)rows;
} // 스코프 종료 시 커넥션 자동 반납
```

## 빌드 옵션

| 옵션 | 기본값 | 설명 |
|------|--------|------|
| `KCENON_WITH_COMMON_SYSTEM` | `ON` | 필수 `common_system` 통합 |
| `KCENON_WITH_THREAD_SYSTEM` | `OFF` | 선택적 `thread_system` 비동기 실행기 |
| `KCENON_WITH_MONITORING_SYSTEM` | `OFF` | 선택적 `monitoring_system` 메트릭 |
| `KCENON_WITH_CONTAINER_SYSTEM` | `OFF` | 선택적 `container_system` 직렬화 |
| `USE_POSTGRESQL` | `ON` | PostgreSQL 백엔드 활성화 |
| `USE_SQLITE` | `OFF` | SQLite 백엔드 활성화 |
| `USE_MONGODB` | `OFF` | MongoDB 백엔드 활성화 (실험적) |
| `USE_REDIS` | `OFF` | Redis 백엔드 활성화 (실험적) |
| `USE_OPENSSL` | `ON` | OpenSSL TLS 및 암호화 활성화 |
| `USE_UNIT_TEST` | `ON` | 유닛 테스트 빌드 |
| `DATABASE_BUILD_INTEGRATION_TESTS` | `ON` | 통합 테스트 빌드 |
| `DATABASE_BUILD_BENCHMARKS` | `OFF` | 벤치마크 타깃 빌드 |
| `BUILD_FUZZERS` | `OFF` | libFuzzer 타깃 빌드 (Clang 필요) |
| `DATABASE_DISABLE_LEGACY_HEADERS` | `OFF` | 구 `<database/...>` 포워딩 헤더 설치 생략 |

표준 `<kcenon/database/...>` 헤더 경로와 `kcenon::database` 네임스페이스를 사용하세요. 구 `<database/...>` 쉼과 `namespace database` 별칭은 deprecated이며 `v2.0.0`에서 제거될 예정입니다.

## 에코시스템 통합

`database_system`은 14개 저장소 kcenon C++20 에코시스템의 **Tier 3**에 위치합니다. `common_system`(Tier 0)을 필수로 의존하며 `thread_system`, `container_system`, `logger_system`, `monitoring_system`과 선택적으로 연동합니다. 하위 선택 소비자로 `pacs_system`과 `pacs_bridge`가 있습니다.

```mermaid
graph TD
    A[common_system - Tier 0] --> DB[database_system - Tier 3]
    T[thread_system - Tier 1] -. optional .-> DB
    C[container_system - Tier 1] -. optional .-> DB
    M[monitoring_system - Tier 3] -. optional .-> DB
    DB -. optional .-> P[pacs_system / pacs_bridge]
```

자세한 의존성 매트릭스는 [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md), 전체 14개 저장소 카탈로그는 [kcenon Ecosystem Overview](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md)를 참조하세요.

## 문서

| 문서 | 설명 |
|------|------|
| [시작 가이드](docs/GETTING_STARTED.md) | 환경 설정, 빌드 옵션 및 첫 연결 |
| [백엔드 매트릭스](docs/BACKENDS.md) | 백엔드별 지원 수준 및 CMake/vcpkg 기본값 |
| [아키텍처](docs/ARCHITECTURE.kr.md) | 코어 DAL 아키텍처 및 커넥션 풀링 |
| [API 레퍼런스](docs/API_REFERENCE.kr.md) | `database_manager`, `connection_pool`, `query_builder` API |
| [ORM 가이드](docs/ORM_GUIDE.md) | 엔티티 매핑 및 타입 안전 쿼리 빌더 |
| [벤치마크](docs/BENCHMARKS.kr.md) | 재현 가능한 벤치마크 스위트 및 측정 방법론 |
| [SOUP 준수](docs/SOUP.md) | IEC 62304 서드파티 소프트웨어 출처 |
| [변경 이력](CHANGELOG.md) | 릴리스 이력 및 `v2.0.0` 호환성 변경 안내 |
| [문서 색인](docs/README.kr.md) | 전체 문서 레지스트리 |

## 기여 및 라이선스

기여는 Pull Request로 환영하며, 가이드라인은 [docs/contributing/CONTRIBUTING.md](docs/contributing/CONTRIBUTING.md) 및 [GitHub Issues](https://github.com/kcenon/database_system/issues)를 참조하세요.

Apache-2.0 WITH LLVM-exception — 자세한 내용은 [LICENSE](LICENSE) 파일을 참조하세요.
