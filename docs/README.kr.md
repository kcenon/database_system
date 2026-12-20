---
doc_id: "DBS-GUID-004"
doc_title: "Database System 문서"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "GUID"
---

# Database System 문서

> **SSOT**: This document is the single source of truth for **Database System 문서**.

> **Language:** [English](README.md) | **한국어**

## 목차

- [문서 개요](#문서-개요)
  - [사용 가능한 문서](#사용-가능한-문서)
  - [빠른 시작](#빠른-시작)
- [프로젝트 정보](#프로젝트-정보)
  - [현재 상태](#현재-상태)
  - [지원 데이터베이스](#지원-데이터베이스)
  - [주요 기능](#주요-기능)
- [문서 구조](#문서-구조)
- [사용 사례별 문서](#사용-사례별-문서)
- [문서 로드맵](#문서-로드맵)

멀티 백엔드 지원, 스레드 안전 로컬 커넥션 풀링, 플루언트 쿼리 빌더를 갖춘 Database System (v2.0.0) C++20 데이터 접근 계층(DAL) 문서 허브입니다.

## 문서 개요

### 사용 가능한 문서

| 문서 | 설명 | 대상 |
|------|------|------|
| **[API Reference](API_REFERENCE.kr.md)** | `database_backend`, `database_manager`, `connection_pool`, `query_builder` API 레퍼런스 | 개발자 |
| **[Architecture](ARCHITECTURE.kr.md)** | 계층형 DAL 아키텍처 및 에코시스템 의존성 | 아키텍트, 개발자 |
| **[Backends Matrix](BACKENDS.md)** | 백엔드 지원 수준 및 CMake/vcpkg 기본값 | 개발자, DevOps |
| **[Build Guide](guides/BUILD_GUIDE.kr.md)** | 빌드 지침, 프리셋 및 문제 해결 | 개발자, DevOps |
| **[Samples Guide](guides/SAMPLES_GUIDE.kr.md)** | 샘플 프로그램 안내 | 개발자, 학습자 |
| **[Performance Benchmarks](BENCHMARKS.kr.md)** | 벤치마크 요약 및 측정 방법론 | 아키텍트, DevOps |
| **[Performance Baseline](performance/BASELINE.kr.md)** | `v2.2.0` 기준선 및 Tier 3 / P0-P3 실측 메트릭 | 아키텍트, DevOps |
| **[Documentation Index (SSOT)](README.md)** | 전체 활성 문서 SSOT 레지스트리 | 모든 기여자 |

### 빠른 시작

1. **개발자**: [프로젝트 README](../README.kr.md)부터 시작한 후 [API Reference](API_REFERENCE.kr.md)로 이동
2. **DevOps**: 배포 및 빌드 구성 지침은 [Build Guide](guides/BUILD_GUIDE.kr.md)와 [Backends Matrix](BACKENDS.md) 확인
3. **학습용**: 실습 예제는 [Samples Guide](guides/SAMPLES_GUIDE.kr.md) 및 [Quick Start](guides/QUICK_START.kr.md) 참고
4. **성능**: 실측 수치는 [Performance Benchmarks](BENCHMARKS.kr.md) 및 [Baseline](performance/BASELINE.kr.md) 검토

## 프로젝트 정보

### 현재 상태
- **버전**: `2.0.0` (오류 코드 대역 재매핑 `#600`)
- **C++ 표준**: C++20 (`CMAKE_CXX_STANDARD 20`)
- **라이선스**: Apache-2.0 WITH LLVM-exception

### 지원 데이터베이스
- **PostgreSQL** (`backends::postgresql_backend`, Stable, `USE_POSTGRESQL=ON`)
- **SQLite** (`backends::sqlite_backend`, Stable, `USE_SQLITE=OFF`)
- **MongoDB** (`backends::mongodb_backend`, Experimental, `USE_MONGODB=OFF`)
- **Redis** (`backends::redis_backend`, Experimental, `USE_REDIS=OFF`)

> 참고: MySQL 백엔드는 `#418`에서 제거되었으며, Asio 의존성은 `#643`에서 제거되었습니다.

### 주요 기능
- **멀티 백엔드 추상화**: `core::database_backend` + `core::backend_base<Derived, Type>` CRTP + `core::backend_registry`
- **로컬 커넥션 풀링 (`#568`)**: `core::pool::connection_pool::create()` 및 이동 전용 RAII `pooled_connection`
- **쿼리 빌더**: `query_builder` 및 스레드 안전 `immutable_query_builder`
- **오류 처리**: `kcenon::common::Result<T>` / `VoidResult` (`[-599, -500]` 대역)
- **보안 및 비동기**: OpenSSL 3.3+ TLS/암호화 및 `async_executor` (`typed_future_job`)

## 문서 구조

### 핵심 문서

- **[API Reference](API_REFERENCE.kr.md)**: `core::database_backend`, `database_manager(context)`, `core::pool::connection_pool`, `query_builder`, `immutable_query_builder`, `unified_database_system`, C++20 Concepts
- **[Build Guide](guides/BUILD_GUIDE.kr.md)**: 플랫폼별 빌드, vcpkg 및 CMake 프리셋 구성
- **[Samples Guide](guides/SAMPLES_GUIDE.kr.md)**: 기본 연결, 쿼리 빌더, ORM, 트랜잭션, 통합 예제
- **[Performance Benchmarks](BENCHMARKS.kr.md)** & **[Baseline](performance/BASELINE.kr.md)**: Apple M1 Release 실측 데이터 및 회귀 기준
- **[Changelog](../CHANGELOG.md)**: 버전별 변경 이력 및 마이그레이션 안내
- **[Project README](../README.kr.md)**: 프로젝트 개요, 빠른 시작, 빌드 옵션

## 사용 사례별 문서

### 새 사용자
1. 개요를 위해 [Project README](../README.kr.md)부터 시작
2. 시작하기 위해 [Build Guide](guides/BUILD_GUIDE.kr.md) 및 [Quick Start](guides/QUICK_START.kr.md) 따라하기
3. 실습 학습을 위해 [Samples Guide](guides/SAMPLES_GUIDE.kr.md) 탐색
4. 필요에 따라 [API Reference](API_REFERENCE.kr.md) 참조

### 숙련된 개발자
1. 세부 API는 [API Reference](API_REFERENCE.kr.md) 및 [Architecture](ARCHITECTURE.kr.md) 검토
2. 성능 분석은 [Performance Benchmarks](BENCHMARKS.kr.md) 및 [Baseline](performance/BASELINE.kr.md) 확인
3. 풀링 설계는 [Connection Pool](advanced/POOLING.md) 참조
4. 구 API 전환은 [Legacy API Migration Guide](migration/legacy_api.md) 참조

### DevOps 및 시스템 관리자
1. 배포 전략을 위해 [Build Guide](guides/BUILD_GUIDE.kr.md)와 [Backends Matrix](BACKENDS.md) 확인
2. 튜닝 및 기준선 확인은 [Performance Benchmarks](BENCHMARKS.kr.md) 및 [Tuning Guide](performance/TUNING_GUIDE.md) 검토
3. 보안 준수는 [SOUP](SOUP.md) 및 [ISO 27001](compliance/ISO_27001.md) 확인
4. 버전 계획은 [Changelog](../CHANGELOG.md) 참조

## 문서 로드맵

### 현재 (`v2.0.0`)
- 코드베이스 기준 API 레퍼런스 및 아키텍처 문서 최신화
- `v2.2.0` 실측 기준선과 벤치마크 동기화
- 선언형 라이트/다크 SVG 다이어그램 전환 및 자동화 `doc_audit` / `diagram-gen` 검증 적용

---

**최종 업데이트**: 2026-12-20
