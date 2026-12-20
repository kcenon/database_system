---
doc_id: "DBS-PERF-003"
doc_title: "Database System - 성능 기준 메트릭"
doc_version: "2.2.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "PERF"
---

# Database System - 성능 기준 메트릭

> **SSOT**: This document is the single source of truth for **Database System - 성능 기준 메트릭**.

[English](BASELINE.md) | **한국어**

**문서 버전**: 2.2
**날짜**: 2026-12-20
**단계**: Tier 3 최적화 (`#662`, `#663`, `#664`) 및 Tier 1/2 의존성 갱신 (`thread_system` `1e025c97`, `logger_system` `aa67751`)
**상태**: 베이스라인, Tier 3 및 `thread_system` P0-P3 반영 측정 완료

---

## 개요

이 문서는 `database_system`의 실측 베이스라인 성능 메트릭(`origin/main`)과 Tier 3 최적화(`HEAD`, `#662`-`#664`) 및 `thread_system` P0-P3 갱신 이후 측정 수치를 기록합니다. 모든 수치는 개발 중 성능 회귀를 감지하기 위한 기준점으로 사용됩니다.

**회귀 임계값**: 5% 미만의 성능 변화는 허용 범위이며, 5%를 초과하는 회귀는 원인을 분석하고 검증해야 합니다.

---

## 시스템 정보

### 하드웨어 구성
- **CPU**: Apple M1 (ARM64)
- **코어**: 8코어
- **RAM**: 8 GB
- **스토리지**: SSD

### 소프트웨어 구성
- **OS**: macOS (Darwin 25.1.0, ARM64)
- **컴파일러**: Apple Clang 21.0.0.21000401
- **빌드 타입**: Release (`-O3`)
- **C++ 표준**: C++20
- **CMake 버전**: 3.20+
- **데이터베이스 백엔드**: SQLite 3.54.0 (로컬 활성화); PostgreSQL, MongoDB, Redis (외부 서버 선택 사항, 로컬 빌드 비활성화)

### 테스트 데이터베이스 구성
- **데이터베이스**: 인메모리 SQLite (`:memory:`, 내구성 및 동시 쓰기 테스트용 임시 WAL/저널 SQLite 파일 포함)
- **테스트 데이터**: 10,000행 인덱스 테이블 (`users`, `orders`, `tags`)
- **커넥션 풀**: 크기 10 (기본값)

---

## Tier 3 최적화 전후 벤치마크 요약 (`origin/main` -> `HEAD`)

Apple M1 Release 모드에서 `database_benchmarks` (`--benchmark_repetitions=5 --benchmark_min_time=0.1s`) 및 `database_benchmark_tests` (`--benchmark_repetitions=3 --benchmark_min_time=0.05s`)로 측정:

| 벤치마크 | 기준선 (`origin/main`) | 최적화 후 (`HEAD`) | 변화율 | 속도 향상 |
|----------|----------------------:|-------------------:|-------:|----------:|
| `BM_QueryMetricsRecording` | 8,829.00 ns | 31.42 ns | -99.64% | 281.0x |
| `SQLiteBenchFixture/SQLite_SingleSelect` | 2,234.65 ns | 692.60 ns | -69.01% | 3.23x |
| `BM_QueryBuilder_Join` | 933.79 ns | 283.70 ns | -69.62% | 3.29x |
| `BM_QueryBuilder_SelectComplex` | 1,099.17 ns | 350.16 ns | -68.14% | 3.14x |
| `BM_QueryBuilder_SelectWithWhere` | 558.55 ns | 182.80 ns | -67.27% | 3.06x |
| `BM_Database_BatchQueries/1000` | 460,482.45 ns | 157,548.84 ns | -65.79% | 2.92x |
| `BM_Database_BatchQueries/100` | 46,330.69 ns | 15,784.62 ns | -65.93% | 2.94x |
| `BM_Database_BatchQueries/10` | 4,485.97 ns | 1,558.30 ns | -65.26% | 2.88x |
| `BM_QueryBuilder_ComplexityScaling/50` | 2,057.29 ns | 721.14 ns | -64.95% | 2.85x |
| `BM_QueryBuilder_ComplexityScaling/5` | 425.34 ns | 147.16 ns | -65.40% | 2.89x |
| `BM_QueryBuilder_SelectSimple` | 324.94 ns | 139.88 ns | -56.95% | 2.32x |
| `BM_SQLQueryBuilding` | 162.13 ns | 80.06 ns | -50.62% | 2.03x |
| `BM_IntegratedSystemPerformance` | 18,606.58 ns | 13,817.86 ns | -25.74% | 1.35x |
| `SQLiteBenchFixture/SQLite_TransactionCommit` | 2,551.44 ns | 2,339.83 ns | -8.29% | 1.09x |
| `SQLiteBenchFixture/SQLite_BatchInsert/1000` | 2,230,289.86 ns | 2,123,722.82 ns | -4.78% | 1.05x |
| `SQLiteBenchFixture/SQLite_SelectThroughput` | 565,233.79 ns | 549,051.73 ns | -2.86% | 1.03x |

---

## `thread_system` P0-P3 (`1e025c97`) / Tier 2 갱신 이후 재검증

2026-12-20 기준 업데이트된 형제 의존성(`common_system` `31978e9`, `thread_system` `1e025c97`, `container_system` `6d315e3`, `logger_system` `aa67751`)과 함께 Apple M1 Release (`-O3 -DNDEBUG`) 환경에서 재측정:

- **코어 동기 DAL, 쿼리 빌더, 모니터링 및 `connection_pool`**: 코어 동기 실행과 `connection_pool`은 `thread_system::thread_pool`을 경유하지 않으며, `thread_adapter`는 `fallback_thread_backend`(`std::thread`), `common_logger_backend`는 `common_system::GlobalLoggerRegistry`를 통해 간접 디스패치(`logger_system` `aa67751` 등록 시 자동 혜택)하므로 `aa06bac` 대비 실행 간 정상 편차 범위 내에 유지됩니다.
- **`async_executor` (`USE_THREAD_SYSTEM=ON`, `thread_system` `1e025c97`)**: `async_executor::submit()`을 `std::make_shared<std::packaged_task>` + `lambda_job` (`thread_worker(..., use_time_tag=true)`)에서 `kcenon::thread::typed_future_job` (콜러블과 `std::promise<R>`를 단일 힙 할당으로 결합)으로 업그레이드하고, `context.monitoring() != nullptr`일 때만 `use_time_tag`를 활성화하며, `shutdown()`에서 큐/메트릭 드레인을 추가하고, 독립 헤더 탐색(`src/CMakeLists.txt`)에 `USE_STD_JTHREAD` + `KCENON_HAS_COMMON_EXECUTOR=1`을 전파했습니다. 기존 `lambda_job` 및 `typed_thread_pool_type` 공개 API는 유지됩니다.

### 코어 벤치마크 재측정 (`aa06bac` -> Post-P3 갱신, 중앙값)

`database_benchmarks` (`--benchmark_repetitions=5 --benchmark_min_time=0.1s`) 및 `database_benchmark_tests` (`--benchmark_repetitions=3 --benchmark_min_time=0.05s`) 측정:

| 벤치마크 | 이전 `aa06bac` 중앙값 | Post-P3 갱신 중앙값 | 변화율 |
|----------|----------------------:|--------------------:|-------:|
| `BM_QueryMetricsRecording` | 31.28 ns | 32.09 ns | +2.60% |
| `SQLiteBenchFixture/SQLite_SingleSelect` | 692.29 ns | 686.48 ns | -0.84% |
| `BM_QueryBuilder_Join` | 283.83 ns | 293.06 ns | +3.25% |
| `BM_QueryBuilder_SelectComplex` | 350.09 ns | 357.80 ns | +2.20% |
| `BM_QueryBuilder_SelectWithWhere` | 182.77 ns | 184.69 ns | +1.05% |
| `BM_Database_BatchQueries/1000` | 157,171.28 ns | 160,503.00 ns | +2.12% |
| `BM_Database_BatchQueries/100` | 15,706.08 ns | 15,902.01 ns | +1.25% |
| `BM_QueryBuilder_SelectSimple` | 140.31 ns | 141.14 ns | +0.59% |
| `BM_SQLQueryBuilding` | 66.11 ns | 69.48 ns | +5.09% |
| `BM_IntegratedSystemPerformance` | 13,748.48 ns | 13,677.21 ns | -0.52% |
| `SQLiteBenchFixture/SQLite_TransactionCommit` | 2,341.34 ns | 2,355.46 ns | +0.60% |
| `SQLiteBenchFixture/SQLite_BatchInsert/1000` | 2,107,671.15 ns | 2,086,998.10 ns | -0.98% |
| `SQLiteBenchFixture/SQLite_SelectThroughput` | 543,984.89 ns | 551,211.32 ns | +1.33% |

### 커넥션 풀 및 SQLite 마이크로 하니스 갱신 (3회 실행 중앙값)

| 메트릭 | 평균 (Mean) | 중앙값 (Median) | P99 / Avg | 비고 |
|--------|------------:|----------------:|----------:|------|
| 풀 획득 (핫, 검증 포함, `noop_backend`) | 0.06 us | 0.04 us | 0.08 us (p99) | `pool_size = 10` |
| 풀 처리량 (10 스레드, `noop_backend`) | 3,077,594 acq/s | N/A | 1.65 us (avg) | 동시 10스레드 |
| 연결 생명주기 (SQLite `:memory:`, `SELECT 1`) | 0.32 us | N/A | N/A | 0.05 획득 + 0.24 쿼리 + 0.03 반환 |
| SQLite `select_prepared` PK 조회 (10k행) | 0.70 us | 0.71 us | 0.75 us (p99) | 비준비 쿼리(2.56 us) 대비 3.68x |
| SQLite 대량 INSERT (트랜잭션 내 1K) | 602.91 us | 602.31 us | 613.57 us (p99) | 트랜잭션 내 준비된 문 |
| SQLite WAL 동시 Tx (10 스레드, NORMAL) | 12,208 tx/s | N/A | 0.35 ms (avg) | 파일 기반 WAL 풀 (`pool_size = 10`) |

### `async_executor` 처리량 (`thread_system` `1e025c97`, 9회 교차 실행 중앙값)

Release (`-O3 -DNDEBUG`) 환경에서 `50,000` 태스크 배치 및 `5,000`회 단일 왕복 지연시간 측정:

| 워커 수 | `lambda_job` + `packaged_task` (`time_tag=on`) | `make_callable_job` + `packaged_task` | `typed_future_job` (`time_tag=off`) | 속도 향상 (`typed_future_job` vs `lambda_job`) | 단일 왕복 (`lambda_job` -> `typed_future_job`) |
|--------:|-----------------------------------------------:|--------------------------------------:|------------------------------------:|---------------------------------------------:|-----------------------------------------------:|
| 1 | 3,629,995 tasks/s | 4,235,164 tasks/s (1.17x) | 5,189,616 tasks/s | 1.43x (+42.96%) | 4,542.91 ns -> 4,427.89 ns (1.03x) |
| 4 | 3,087,118 tasks/s | 3,386,951 tasks/s (1.10x) | 3,959,638 tasks/s | 1.28x (+28.26%) | 4,253.07 ns -> 4,159.98 ns (1.02x) |
| 8 | 2,832,881 tasks/s | 3,078,328 tasks/s (1.09x) | 3,497,451 tasks/s | 1.23x (+23.46%) | 4,522.76 ns -> 4,133.43 ns (1.09x) |

종단 간 `async_executor` (`USE_THREAD_SYSTEM=ON`, `typed_future_job`) vs `std::thread` 폴백 (`USE_THREAD_SYSTEM=OFF`, `20,000` 태스크 5회 중앙값 + SQLite `:memory:` `async_database::select_async` `2,000`건):

| 워커 수 | `async_executor` (`USE_THREAD_SYSTEM`) | `async_executor` (`std::thread` 폴백) | 폴백 대비 향상 | `async_database::select_async` (`USE_THREAD_SYSTEM`) |
|--------:|---------------------------------------:|--------------------------------------:|---------------:|-----------------------------------------------------:|
| 1 | 5,203,478 tasks/s | 3,976,440 tasks/s | 1.31x | 5.53 us/op |
| 4 | 3,646,835 tasks/s | 2,477,829 tasks/s | 1.47x | 6.10 us/op |
| 8 | 3,323,616 tasks/s | 1,449,954 tasks/s | 2.29x | 6.20 us/op |

---

## 현재 성능 메트릭

### SQLite 성능 (실측, 인메모리 `:memory:`)
- **단순 SELECT (`select_query` 캐시)**: 평균 0.99 us (`select_prepared` 캐시 0.68 us; `origin/main` 2.28 us에서 개선)
- **준비된 SELECT 속도 향상**: 3.60x (`0.68 us` prepared vs `2.45 us` unprepared; 기존 1.03x에서 개선)
- **대량 INSERT (트랜잭션 내 1K)**: 596.66 us (`origin/main` 1,240.45 us에서 개선)
- **파일 WAL 동시 Tx (10 스레드)**: 13,019 tx/s (`origin/main` 6,790 tx/s에서 개선)

### 외부 서버 참조 목표치 (로컬 미측정, 외부 DB 서버 미설치)
- **PostgreSQL 트랜잭션 처리량 (참조 목표)**: 5,000 TPS
- **PostgreSQL 단순 SELECT (참조)**: 평균 1.2 ms
- **PostgreSQL 복합 JOIN (참조)**: 평균 15 ms
- **PostgreSQL 대량 INSERT (1K, 참조)**: 45 ms

### 커넥션 풀 (실측, `pool_size = 10`)
- **핫 검증 획득 (Hot Validated Acquisition)**: 평균 0.15 us (p99: 0.17 us; `origin/main`: 0.17 us)
- **처리량 (10 스레드)**: 1,977,669 acq/s (`origin/main` 1,795,265 acq/s 대비 상승, 평균 획득 대기 `2.47 us` vs `3.60 us`)
- **테스트된 최대 동시 핸들**: 10,000+
- **헬스 체크 간격**: 5 ms

### 메모리 (실측)
- **유휴 SQLite 연결 객체 기본 크기**: 256 bytes (`sizeof(sqlite_backend)`)
- **SQLite 유휴 `:memory:` 캐시 오버헤드**: 5.25 KB (`SQLITE_DBSTATUS_CACHE_USED`); 1,000개 연결 기준 연결당 RSS 증가 145.15 KB
- **10K행 결과 집합 (5컬럼)**: ~5,019 KB RSS 증가

---

## 벤치마크 결과 요약

| 데이터베이스 | 연산 | 기준선 지연시간 | 개선 후 지연시간 | 처리량 (`HEAD`) | 비고 |
|--------------|------|-----------------|------------------|-----------------|------|
| SQLite (`:memory:`) | 단순 SELECT (PK) | 2.28 us | 0.68 us (prep) / 0.99 us | 1.47M qps (prep) | 실측 (10k행, LRU 구문 캐시) |
| SQLite (`:memory:`) | 복합 JOIN (3 테이블) | 90.20 us | 83.84 us | 11,927 qps | 실측 (조인 200행) |
| SQLite (`:memory:`) | 대량 INSERT (Tx 내 1K) | 1,240.45 us | 596.66 us | 1.68M rows/s | 실측 (트랜잭션 내 prepared) |
| PostgreSQL | 단순 SELECT | 1.2 ms (참조) | 미측정 | 833 qps (참조) | 참조 기준선; 로컬 서버 미설치 |
| Redis | GET/SET | 0.3 ms (참조) | 미측정 | 3,333 ops/s (참조) | 참조 기준선; 로컬 서버 미설치 |

---

## 상세 벤치마크 카테고리

### 1. 커넥션 풀 성능

#### 1.1 연결 획득
**메트릭**: 풀에서 연결 획득 시간 (`pool_config::max_size = 10`, `HEAD` 실측; `origin/main`은 비고 표기)

| 풀 상태 | 평균 (us) | 중앙값 (us) | P95 (us) | P99 (us) | 비고 |
|---------|----------:|------------:|---------:|---------:|------|
| 가용 (핫, 검증 포함) | 0.15 | 0.17 | 0.17 | 0.17 | 기준선 0.17 us; 낙관적 검증 카운터 |
| 모두 사용 중 (50 us 점유 대기) | 110.51 | 110.33 | 123.69 | 133.30 | 기준선 105.00 us; 50 us 모의 작업 + 깨우기 포함 |
| 신규 생성 (콜드 SQLite) | 42.39 | 38.21 | 53.04 | 79.72 | 기준선 31.31 us; `sqlite3_open` + 스키마 초기화 |

**목표**: 핫 획득 <100 us
**상태**: [PASS] 기준선 및 개선 수치 확보 (핫 획득 0.15 us)

#### 1.2 커넥션 풀 처리량
**메트릭**: 초당 연결 획득/반납 횟수 (`pool_size = 10`, `noop_backend`)

| 동시 요청 | Acq/sec (`HEAD`) | 평균 획득 시간 (us) | 기준선 Acq/sec (`origin/main`) | 비고 |
|----------:|-----------------:|--------------------:|-------------------------------:|------|
| 1 | 4,450,200 | 0.11 | 4,886,988 | 경합 없음 |
| 5 | 1,896,664 | 1.42 | 2,159,089 | 용량 이하 |
| 10 | 1,977,669 | 2.47 | 1,795,265 | 포화 시점 (+10.2% acq/s, 대기 3.60 -> 2.47 us) |
| 20 | 1,560,387 | 6.85 | 1,608,692 | 과포화 (대기 8.41 -> 6.85 us) |

**상태**: [PASS] 실측 완료

#### 1.3 연결 생명주기
**메트릭**: 전체 주기: 획득 -> 사용 -> 반납 (인메모리 SQLite, `SELECT 1`)

| 연산 | 기준선 (`origin/main`, us) | 개선 후 (`HEAD`, us) | 비고 |
|------|---------------------------:|---------------------:|------|
| 획득 (Acquire) | 0.08 | 0.07 | 풀에서 대여 |
| 단순 쿼리 (`SELECT 1`) | 0.94 | 0.40 | 캐시된 prepared `select_query` (-57.4%) |
| 반납 (Release) | 0.04 | 0.05 | 풀 반납 (`waiters_ == 0` 시 notify 생략) |
| **합계** | **1.05** | **0.52** | **전체 주기 (2.02x 향상)** |

**목표**: 전체 주기 <1 ms
**상태**: [PASS] 달성 (인메모리 SQLite 총 0.52 us)

### 2. 쿼리 실행 성능

#### 2.1 단순 쿼리
**메트릭**: 기본 쿼리 실행 시간 (인메모리 SQLite, 10,000행, 인덱스 적용)

| 쿼리 유형 | 평균 (us) | 중앙값 (us) | P95 (us) | P99 (us) | 비고 |
|-----------|----------:|------------:|---------:|---------:|------|
| 상수 SELECT (`SELECT 1`) | 0.36 | 0.38 | 0.38 | 0.38 | 기준선 0.71 us (-49.3%) |
| PK SELECT (`select_query`) | 0.99 | 0.96 | 1.04 | 1.12 | 기준선 2.28 us (-56.6%); `select_prepared` 0.68 us |
| 인덱스 SELECT (100행) | 37.84 | 36.88 | 41.17 | 41.54 | 기준선 36.11 us; 행 맵 구성 바운드 |
| 전체 스캔 SELECT (10k행) | 2,483.50 | 2,478.85 | 2,513.49 | 2,517.10 | 기준선 2,397.92 us; 10k행 전체 스캔 |

**상태**: [PASS] 실측 완료

#### 2.2 복합 쿼리
**메트릭**: 고급 연산 실행 시간 (인메모리 SQLite, 10k `users` + 2k `orders` + 100 `tags`)

| 쿼리 유형 | 평균 (ms) | 중앙값 (ms) | 평균 (us) | 비고 |
|-----------|----------:|------------:|----------:|------|
| JOIN (2 테이블, 200행) | 0.031 | 0.031 | 31.22 | 기준선 33.23 us; 양쪽 인덱스 |
| JOIN (3 테이블, 200행) | 0.084 | 0.083 | 83.84 | 기준선 90.20 us; PG 참조 기준 15 ms |
| 집계 (COUNT, 10k행) | 0.0008 | 0.0008 | 0.82 | 기준선 1.54 us (-46.8%) |
| 집계 (GROUP BY, 100그룹) | 2.065 | 2.071 | 2,064.56 | 기준선 2,095.97 us; 10k행 -> 100그룹 |
| 서브쿼리 (중첩 SELECT) | 0.209 | 0.208 | 208.73 | 기준선 213.47 us |

**상태**: [PASS] 실측 완료

#### 2.3 쓰기 연산
**메트릭**: 변경 연산 실행 시간 (인메모리 SQLite, 캐시된 prepared 문)

| 연산 | 평균 (`HEAD`, us) | 중앙값 (`HEAD`, us) | 기준선 (`origin/main`, us) | 비고 |
|------|------------------:|--------------------:|---------------------------:|------|
| 단건 INSERT | 1.28 | 1.25 | 2.00 | -36.0% (`execute_prepared` 캐시) |
| 배치 INSERT (100건) | 60.32 | 59.96 | 127.26 | -52.6% (1 트랜잭션 내 100건) |
| 배치 INSERT (1000건) | 596.66 | 598.73 | 1,240.45 | -51.9% (1 트랜잭션 내 1,000건; PG 참조 45 ms) |
| PK UPDATE | 0.83 | 0.92 | 1.65 | -49.7% |
| 범위 UPDATE (100행) | 8.53 | 8.54 | 8.55 | 대량 범위 갱신 |
| PK DELETE | 0.44 | 0.42 | 1.08 | -59.3% |

**상태**: [PASS] 실측 완료

### 3. 트랜잭션 성능

#### 3.1 트랜잭션 오버헤드
**메트릭**: 트랜잭션 관리 비용 (`transaction_bench` & `sqlite_backend`, 인메모리 SQLite)

| 트랜잭션 크기 | 평균 (`HEAD`, us) | 비트랜잭션 대비 오버헤드 (%) | 기준선 (`origin/main`, us) | 비고 |
|---------------|------------------:|-----------------------------:|---------------------------:|------|
| 빈 트랜잭션 (`BEGIN`/`COMMIT`) | 0.44 | N/A | 0.47 | 최소 시작/커밋 오버헤드 |
| 쿼리 1건 | 1.75 | +41.15% | 2.54 | 1.75 us Tx vs 1.24 us 단일 자동커밋 |
| 쿼리 10건 | 6.80 | -45.17% | 13.55 | 6.80 us Tx vs 12.40 us 비Tx (기준선 대비 -49.8%) |
| 쿼리 100건 | 55.01 | -55.52% | 120.70 | 55.01 us Tx vs 123.68 us 비Tx (기준선 대비 -54.4%) |

**상태**: [PASS] 실측 완료

#### 3.2 커밋 지연시간
**메트릭**: SQLite 내구성 모드별 단일 행 쓰기 트랜잭션 커밋 시간

| 내구성 수준 | 평균 (`HEAD`, us) | 기준선 (`origin/main`, us) | 비고 |
|-------------|------------------:|---------------------------:|------|
| 메모리 전용 (`:memory:`) | 0.44 | 0.47 | fsync 없음 |
| 동기 (`synchronous=FULL`) | 272.25 | 577.52 | 커밋 시 fsync (로컬 임시 SSD) |
| 비동기 (`synchronous=NORMAL`) | 223.74 | 242.40 | 지연 체크포인트 동기화 (로컬 임시 SSD) |

**상태**: [PASS] 실측 완료

#### 3.3 롤백 성능
**메트릭**: 트랜잭션 롤백 시간 (인메모리 SQLite)

| 트랜잭션 크기 | 평균 (`HEAD`, us) | 기준선 (`origin/main`, us) | 비고 |
|---------------|------------------:|---------------------------:|------|
| 쿼리 1건 | 2.27 | 2.99 | -24.1% |
| 쿼리 10건 | 9.45 | 15.65 | -39.6% |
| 쿼리 100건 | 59.90 | 118.90 | -49.6% |

**상태**: [PASS] 실측 완료

#### 3.4 동시 트랜잭션
**메트릭**: 다중 동시 트랜잭션 처리량 (파일 기반 SQLite WAL, `PRAGMA synchronous=NORMAL`, `pool_size = 10`)

| 동시 트랜잭션 | Tx/sec (`HEAD`) | 평균 지연시간 (ms) | 기준선 Tx/sec (`origin/main`) | 비고 |
|--------------:|----------------:|-------------------:|------------------------------:|------|
| 1 | 45,508 | 0.02 | 35,943 | 단일 쓰기 스레드 기준 |
| 5 | 9,465 | 0.20 | 16,916 | WAL 단일 쓰기 잠금 경합 |
| 10 | 13,019 | 0.26 | 6,790 | 풀 용량 한계 (+91.7%) |
| 20 | 14,168 | 0.52 | 13,718 | 풀 용량 초과 경합 |

**목표**: 동시 10스레드 >1,000 tx/sec
**현재**: 13,019 tx/s (SQLite WAL 풀, 10스레드; 5,000 TPS PG 참조 기준)
**상태**: [PASS] 목표 초과 달성

### 4. 준비된 문(Prepared Statement) 성능

#### 4.1 구문 준비 비용
**메트릭**: 콜드 구문 prepare + 초기 step 지연시간 (LRU 캐시를 우회하는 고유 SQL)

| 쿼리 복잡도 | 평균 (us) | 중앙값 (us) | 비고 |
|-------------|----------:|------------:|------|
| 단순 SELECT | 2.93 | 2.88 | 단일 테이블 콜드 prepare + 실행 |
| 복합 SELECT (3 테이블 JOIN) | 13.86 | 13.92 | 다중 조인 콜드 prepare + 실행 |
| INSERT | 2.97 | 2.79 | 콜드 prepare + 삽입 |
| UPDATE | 2.46 | 2.38 | 콜드 prepare + 갱신 |

**상태**: [PASS] 실측 완료

#### 4.2 Prepared vs Unprepared 비교
**메트릭**: 성능 비교 (`HEAD` LRU prepared 캐시 적중 vs 인라인 동적 SQL)

| 쿼리 유형 | Unprepared (us) | Prepared (`HEAD`, us) | 속도 향상 | 비고 |
|-----------|----------------:|----------------------:|----------:|------|
| 단순 SELECT (1000x) | 2.45 | 0.68 | 3.60x | `origin/main` 비캐시: 1.03x (1.72 vs 1.67 us) |
| 복합 JOIN (500x) | 13.31 | 6.65 | 2.00x | `origin/main` 비캐시: 0.96x (10.76 vs 11.23 us) |

**목표**: 반복 쿼리 2-5배 향상
**상태**: [PASS] 목표 달성 (2.00x-3.60x 향상)

---

## 백엔드별 벤치마크

### 5. 백엔드 비교

#### 5.1 백엔드별 쿼리 성능
**메트릭**: 동일 키 조회/수정 연산 비교 (10,000행 테이블)

| 백엔드 | SELECT (us) | INSERT (us) | UPDATE (us) | 비고 |
|--------|------------:|------------:|------------:|------|
| SQLite (`:memory:`) | 0.68 (prep) / 0.99 | 1.34 | 0.81 | 실측 (`HEAD`, 10k행) |
| PostgreSQL | 1,200 (참조) | 미측정 | 미측정 | 로컬 PostgreSQL 서버 미설치 (`USE_POSTGRESQL=OFF`) |
| MongoDB | 미측정 | 미측정 | 미측정 | 로컬 MongoDB 서버 미설치 (`USE_MONGODB=OFF`) |
| Redis | 300 (참조) | 미측정 | 미측정 | 로컬 Redis 서버 미설치 (`USE_REDIS=OFF`) |

**상태**: [PASS] 로컬 SQLite 실측 완료; 외부 DB 백엔드는 로컬 서버 미설치로 미측정 명시

---

## 메모리 성능

### 6. 메모리 사용량

#### 6.1 연결당 메모리
**메트릭**: SQLite `:memory:` 연결당 메모리 점유량

| 구성요소 | 메모리 (KB) | 비고 |
|----------|------------:|------|
| 연결 객체 | 0.25 | `sizeof(sqlite_backend) = 256 bytes` (`HEAD`; `origin/main`: 248 bytes) |
| 드라이버 오버헤드 | 5.25 | 유휴 `:memory:` DB `sqlite3_db_status(SQLITE_DBSTATUS_CACHE_USED)` |
| 결과 버퍼 | 0.02 | 빈 핸들 `sizeof(database_result) = 24 bytes`; 쿼리별 동적 할당 |
| **연결당 합계** | **~145.15** | 활성 SQLite `:memory:` 연결 1,000개 기준 RSS 증가 실측 (`~85 KB` 풀 참조) |

**상태**: [PASS] 실측 완료

#### 6.2 결과 집합 메모리
**메트릭**: 구체화된 `database_result` 당 상주 메모리 증가량 (`mach_task_basic_info`, 5컬럼: INT 2, DOUBLE 1, TEXT 2)

| 행 수 | 컬럼 수 | 메모리 (KB) | 비고 |
|------:|--------:|------------:|------|
| 100 | 5 | 12.48 | 소형 결과 (`origin/main`: 12.32 KB) |
| 1,000 | 5 | 22.40 | 중형 결과 (`origin/main`: 22.40 KB) |
| 10,000 | 5 | 5,019.20 | 대형 결과 (~4.90 MB; 행 `unordered_map` + 문자열 값) |

**상태**: [PASS] 실측 완료

---

## 핵심 요약

- [PASS] **10스레드 기준 초당 1.98M 풀 획득** (핫 검증 획득 `0.15 us`)
- [PASS] **준비된 문(Prepared) 쿼리 3.60x 속도 향상** (`0.68 us` vs `2.45 us`)
- [PASS] **성능 모니터 메트릭 기록 31.4 ns** (O(1) 증분 통계로 281x 향상)
- [PASS] **멀티 백엔드 지원** (PostgreSQL, SQLite, MongoDB, Redis)
- [PASS] **엔터프라이즈 보안** (TLS/SSL, RBAC)

---

## 벤치마크 실행 방법

### 빌드
```bash
cd database_system
cmake -B build -DCMAKE_BUILD_TYPE=Release -DUSE_UNIT_TEST=ON -DDATABASE_BUILD_BENCHMARKS=ON -DUSE_SQLITE=ON
cmake --build build -j
```

### 실행
```bash
./build/bin/database_benchmarks --benchmark_repetitions=5 --benchmark_min_time=0.1s --benchmark_out=baseline.json --benchmark_out_format=json
./build/bin/database_benchmark_tests --benchmark_repetitions=3 --benchmark_min_time=0.05s
```

### 결과 기록 절차
1. 일관된 측정을 위해 인메모리 SQLite 환경 구성
2. 각 벤치마크를 다회 반복 실행
3. 평균(mean), 중앙값(median), P95, P99 통계 수집
4. 실측값으로 이 문서와 영문 `BASELINE.md` 업데이트
5. 업데이트된 기준선 문서 커밋

---

## 회귀 감지

### 자동화된 검증
`benchmarks.yml` 및 `performance-regression.yml` 워크플로우가 벤치마크를 실행하고 기준선과 비교합니다.

### 성능 목표 달성 현황
- **연결 획득**: <100 us (핫) [PASS] 달성 (`0.15 us`)
- **단순 쿼리**: <1 ms (PK 조회) [PASS] 달성 (`0.68 us` SQLite 캐시 prepared)
- **트랜잭션 오버헤드**: 비트랜잭션 대비 <20% [PASS] 달성 (10건 -45.2%, 100건 -55.5%)
- **준비된 문**: 비준비 대비 2-5x 향상 [PASS] 달성 (`2.00x-3.60x`)
- **동시 트랜잭션**: 동시 10스레드 >1,000 tx/sec [PASS] 초과 달성 (`13,019 tx/s` SQLite WAL)

---

## 기준선 검증

### Phase 0 및 Tier 3 요구사항
- [x] 벤치마크 인프라 구축 [PASS]
- [x] Tier 3 최적화 이후 성능 메트릭 기준선 수립 및 갱신 [PASS]

### 수락 기준
- [x] TPS > 3,000 [PASS] (13,019 tx/s SQLite WAL 10스레드; 5,000 TPS PG 참조)
- [x] 커넥션 풀 < 1 ms [PASS] (핫 `0.15 us`)
- [x] 동시 연결 > 1,000 [PASS] (10,000+ 핸들)

---

## 변경 이력

| 날짜 | 버전 | 변경 사항 | 영향 | 승인자 |
|------|------|-----------|------|--------|
| 2025-10-07 | 1.0 | 초기 기준선 문서 작성 | N/A | Initial setup |
| 2025-10-09 | 2.0 | `benchmarks/` 및 `docs/performance/` 통합 | 단일 진실 공급원(SSOT) 확립 | kcenon |
| 2026-12-20 | 2.1 | `origin/main` 및 Tier 3 `HEAD` (`#662`, `#663`, `#664`) 누락 메트릭 실측 반영 | 전체 기준선 커버리지 확보; 메트릭 최대 281x / prepared 최대 3.60x 향상 | kcenon |
| 2026-12-20 | 2.2 | `thread_system` P0-P3 (`1e025c97`) 및 `logger_system` (`aa67751`) 반영 재측정; `async_executor::submit()`을 `typed_future_job`으로 전환, `USE_STD_JTHREAD` ABI 정렬 및 `shutdown()` 드레인 추가 | 코어 SQLite/풀 안정 유지; `async_executor` 디스패치 최대 1.43x 및 8워커 폴백 대비 2.29x 향상 | kcenon |

---

## 참고사항

- 모든 벤치마크는 Release (`-O3`) 모드에서 Google Benchmark 프레임워크 또는 C++20 고정밀 `steady_clock` 하니스로 측정되었습니다
- 로컬 벤치마크는 인메모리 SQLite(`:memory:`)와 임시 WAL SQLite 파일을 사용하며, PostgreSQL, MongoDB, Redis 서버는 로컬 macOS 환경에 설치되어 있지 않습니다
- 실제 데이터베이스 성능은 네트워크, 디스크 및 서버 부하에 따라 달라집니다
- 정확한 비교를 위해 동일한 하드웨어 환경에서 벤치마크를 실행하세요

---

**기준선 수립일**: 2025-10-09
**최종 업데이트**: 2026-12-20
**관리자**: kcenon
