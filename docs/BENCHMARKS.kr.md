---
doc_id: "DBS-PERF-001"
doc_title: "Database System 성능 벤치마크"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "PERF"
---

# Database System 성능 벤치마크

> **SSOT**: This document is the single source of truth for **Database System 성능 벤치마크**.

**언어:** [English](BENCHMARKS.md) | **한국어**

**최종 업데이트**: 2026-12-20
**버전**: 2.0.0
**공식 기준선**: [docs/performance/BASELINE.kr.md](performance/BASELINE.kr.md) (`v2.2.0`)

이 문서는 `2026-12-20` `v2.2.0` 측정 기준선(`#662`, `#663`, `#664` 및 `thread_system` P0-P3 `1e025c97`)과 동기화된 `database_system`의 재현 가능한 벤치마크 요약입니다.

---

## 목차

- [요약](#요약)
- [코어 벤치마크 결과](#코어-벤치마크-결과)
- [커넥션 풀 성능](#커넥션-풀-성능)
- [async_executor 성능](#async_executor-성능)
- [쿼리 및 트랜잭션 성능 (SQLite)](#쿼리-및-트랜잭션-성능-sqlite)
- [외부 데이터베이스 참조 목표치](#외부-데이터베이스-참조-목표치)
- [메모리 사용량](#메모리-사용량)
- [벤치마크 방법론](#벤치마크-방법론)

---

## 요약

### 핵심 성능 하이라이트 (Apple M1 Release `-O3` 실측)

| 메트릭 | 실측 결과 | 기준선 / 비교 대상 | 속도 향상 |
|--------|----------:|-------------------:|----------:|
| **`BM_QueryMetricsRecording`** | **31.42 ns** (Post-P3 `32.09 ns`) | 8,829.00 ns (`origin/main`) | **281.0x** |
| **`SQLite_SingleSelect`** | **692.60 ns** (Post-P3 `686.48 ns`) | 2,234.65 ns (`origin/main`) | **3.23x** |
| **커넥션 풀 핫 획득** | **중앙값 0.04 us** (평균 `0.06 us`) | `pool_size = 10` (`noop_backend`) | **3.08M acq/s (10T)** |
| **SQLite 준비된 SELECT (`select_prepared`)** | **평균 0.70 us** (중앙값 `0.71 us`) | 2.56 us 비준비 (10k행) | **3.68x** |
| **SQLite WAL 동시 Tx (10T)** | **12,208 - 13,019 tx/s** | 6,790 tx/s (`origin/main`) | **1.92x** |
| **`async_executor` (`typed_future_job`, 1w)** | **5,189,616 tasks/s** | 3,629,995 tasks/s (`lambda_job`) | **1.43x** |
| **`async_executor` vs `std::thread` (8w)** | **3,323,616 tasks/s** | 1,449,954 tasks/s (폴백) | **2.29x** |

### 테스트 플랫폼 요약

- **CPU**: Apple M1 (ARM64, 8코어)
- **RAM**: 8 GB
- **OS**: macOS (Darwin 25.1.0, ARM64)
- **컴파일러**: Apple Clang 21.0.0.21000401 (`-O3 -DNDEBUG`, C++20)
- **로컬 실측 엔진**: SQLite 3.54.0 (`:memory:` 및 임시 WAL 파일)
- **형제 에코시스템 버전**: `common_system` `31978e9`, `thread_system` `1e025c97`, `container_system` `6d315e3`, `logger_system` `aa67751`

---

## 코어 벤치마크 결과

`database_benchmarks` (`--benchmark_repetitions=5 --benchmark_min_time=0.1s`) 및 `database_benchmark_tests` (`--benchmark_repetitions=3 --benchmark_min_time=0.05s`)로 측정:

| 벤치마크 | `origin/main` 기준선 | Tier 3 `HEAD` | Post-P3 갱신 중앙값 | 기준선 대비 향상 |
|----------|---------------------:|--------------:|--------------------:|-----------------:|
| `BM_QueryMetricsRecording` | 8,829.00 ns | 31.42 ns | 32.09 ns | 281.0x |
| `SQLiteBenchFixture/SQLite_SingleSelect` | 2,234.65 ns | 692.60 ns | 686.48 ns | 3.23x |
| `BM_QueryBuilder_Join` | 933.79 ns | 283.70 ns | 293.06 ns | 3.29x |
| `BM_QueryBuilder_SelectComplex` | 1,099.17 ns | 350.16 ns | 357.80 ns | 3.14x |
| `BM_QueryBuilder_SelectWithWhere` | 558.55 ns | 182.80 ns | 184.69 ns | 3.06x |
| `BM_Database_BatchQueries/1000` | 460,482.45 ns | 157,548.84 ns | 160,503.00 ns | 2.92x |
| `BM_Database_BatchQueries/100` | 46,330.69 ns | 15,784.62 ns | 15,902.01 ns | 2.94x |
| `BM_QueryBuilder_SelectSimple` | 324.94 ns | 139.88 ns | 141.14 ns | 2.32x |
| `BM_SQLQueryBuilding` | 162.13 ns | 80.06 ns | 69.48 ns | 2.03x |
| `BM_IntegratedSystemPerformance` | 18,606.58 ns | 13,817.86 ns | 13,677.21 ns | 1.35x |
| `SQLiteBenchFixture/SQLite_TransactionCommit` | 2,551.44 ns | 2,339.83 ns | 2,355.46 ns | 1.09x |
| `SQLiteBenchFixture/SQLite_BatchInsert/1000` | 2,230,289.86 ns | 2,123,722.82 ns | 2,086,998.10 ns | 1.05x |
| `SQLiteBenchFixture/SQLite_SelectThroughput` | 565,233.79 ns | 549,051.73 ns | 551,211.32 ns | 1.03x |

---

## 커넥션 풀 성능

`kcenon::database::core::pool::connection_pool` (`#568`)은 RAII `pooled_connection` 대여 핸들을 갖춘 상한 스레드 안전 커넥션 풀을 제공합니다.

### 마이크로 하니스 갱신 (3회 중앙값, `pool_size = 10`)

| 메트릭 | 평균 | 중앙값 | P99 / 평균 대기 | 비고 |
|--------|-----:|-------:|----------------:|------|
| 풀 획득 (핫, 검증 포함, `noop_backend`) | 0.06 us | 0.04 us | 0.08 us (p99) | 낙관적 검증 |
| 풀 처리량 (10 스레드, `noop_backend`) | 3,077,594 acq/s | N/A | 1.65 us (avg wait) | 동시 10스레드 |
| 연결 생명주기 (SQLite `:memory:`, `SELECT 1`) | 0.32 us | N/A | N/A | 0.05 us 획득 + 0.24 us 쿼리 + 0.03 us 반환 |

### 경합 확장성 (`pool_size = 10`, `noop_backend`)

| 동시 스레드 | Acq/sec (`HEAD`) | 평균 획득 대기 (us) | `origin/main` Acq/sec |
|------------:|-----------------:|--------------------:|----------------------:|
| 1 | 4,450,200 | 0.11 | 4,886,988 |
| 5 | 1,896,664 | 1.42 | 2,159,089 |
| 10 | 1,977,669 | 2.47 | 1,795,265 |
| 20 | 1,560,387 | 6.85 | 1,608,692 |

---

## `async_executor` 성능

Release (`-O3 -DNDEBUG`) 환경에서 `thread_system` `1e025c97` 기준 `50,000` 태스크 배치 및 `5,000`회 단일 왕복 지연시간(9회 교차 실행 중앙값):

| 워커 | `lambda_job` + `packaged_task` | `make_callable_job` + `packaged_task` | `typed_future_job` (`time_tag=off`) | 속도 향상 (`typed_future_job` vs `lambda_job`) | 단일 왕복 |
|-----:|-------------------------------:|--------------------------------------:|------------------------------------:|---------------------------------------------:|----------:|
| 1 | 3,629,995 tasks/s | 4,235,164 tasks/s | 5,189,616 tasks/s | 1.43x (+42.96%) | 4,542.91 -> 4,427.89 ns |
| 4 | 3,087,118 tasks/s | 3,386,951 tasks/s | 3,959,638 tasks/s | 1.28x (+28.26%) | 4,253.07 -> 4,159.98 ns |
| 8 | 2,832,881 tasks/s | 3,078,328 tasks/s | 3,497,451 tasks/s | 1.23x (+23.46%) | 4,522.76 -> 4,133.43 ns |

종단 간 `async_executor` (`USE_THREAD_SYSTEM=ON`) vs `std::thread` 폴백 (`USE_THREAD_SYSTEM=OFF`, `20,000` 태스크 5회 중앙값) 및 SQLite `:memory:` `async_database::select_async` (`2,000`건):

| 워커 | `async_executor` (`USE_THREAD_SYSTEM`) | `async_executor` (`std::thread` 폴백) | 폴백 대비 향상 | `async_database::select_async` |
|-----:|---------------------------------------:|--------------------------------------:|---------------:|-------------------------------:|
| 1 | 5,203,478 tasks/s | 3,976,440 tasks/s | 1.31x | 5.53 us/op |
| 4 | 3,646,835 tasks/s | 2,477,829 tasks/s | 1.47x | 6.10 us/op |
| 8 | 3,323,616 tasks/s | 1,449,954 tasks/s | 2.29x | 6.20 us/op |

---

## 쿼리 및 트랜잭션 성능 (SQLite)

10,000행 인덱스 테이블 기준 (`:memory:` 및 임시 WAL 파일):

| 연산 | 평균 (`HEAD`) | 중앙값 (`HEAD`) | `origin/main` 기준선 | 비고 |
|------|--------------:|----------------:|---------------------:|------|
| `SELECT 1` (상수) | 0.36 us | 0.38 us | 0.71 us | -49.3% |
| PK `SELECT` (`select_query`) | 0.99 us | 0.96 us | 2.28 us | LRU prepared 캐시 |
| `select_prepared` PK 조회 (갱신) | 0.70 us | 0.71 us | 2.56 us (비준비) | 비준비 대비 3.68x |
| `JOIN` (3 테이블, 200행) | 83.84 us | 83.00 us | 90.20 us | 인덱스 조인 |
| 단건 `INSERT` (캐시 prepared) | 1.28 us | 1.25 us | 2.00 us | -36.0% |
| 대량 `INSERT` (Tx 내 1K) | 596.66 us | 598.73 us | 1,240.45 us | 갱신 측정 602.91 us |
| SQLite WAL 동시 Tx (10T) | 12,208 - 13,019 tx/s | N/A | 6,790 tx/s | `PRAGMA synchronous=NORMAL` |

---

## 외부 데이터베이스 참조 목표치

로컬 macOS 환경에 PostgreSQL, MongoDB(실험적), Redis(실험적) 서버가 설치되어 있지 않아 아래 수치는 참조 목표치로만 표기합니다 (MySQL은 `#418`에서 제거됨):

| 백엔드 | 연산 | 참조 목표치 | 로컬 측정 상태 |
|--------|------|------------:|----------------|
| PostgreSQL | 단순 SELECT | 1.2 ms (833 qps) | 로컬 미측정 (PG 서버 없음) |
| PostgreSQL | 트랜잭션 처리량 | 5,000 TPS | 로컬 미측정 (PG 서버 없음) |
| PostgreSQL | 대량 INSERT (1K) | 45 ms | 로컬 미측정 (PG 서버 없음) |
| MongoDB (실험적) | 문서 CRUD | 미측정 | 로컬 미측정 (`USE_MONGODB=OFF`) |
| Redis (실험적) | GET / SET | 0.3 ms (3,333 ops/s) | 로컬 미측정 (`USE_REDIS=OFF`) |

---

## 메모리 사용량

| 구성요소 | 실측 크기 | 비고 |
|----------|----------:|------|
| `sizeof(sqlite_backend)` | 256 bytes | 유휴 SQLite 백엔드 객체 |
| SQLite `:memory:` 캐시 오버헤드 | 5.25 KB | `SQLITE_DBSTATUS_CACHE_USED` |
| 활성 SQLite `:memory:` 연결 RSS | 연결당 ~145.15 KB | 1,000개 연결 평균 |
| `database_result` (100행, 5컬럼) | 12.48 KB | `mach_task_basic_info` RSS 증가 |
| `database_result` (1,000행, 5컬럼) | 22.40 KB | `mach_task_basic_info` RSS 증가 |
| `database_result` (10,000행, 5컬럼) | 5,019.20 KB | `mach_task_basic_info` RSS 증가 |

---

## 벤치마크 방법론

### 빌드 및 실행

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DUSE_UNIT_TEST=ON -DDATABASE_BUILD_BENCHMARKS=ON -DUSE_SQLITE=ON
cmake --build build --parallel

./build/bin/database_benchmarks \
  --benchmark_repetitions=5 --benchmark_min_time=0.1s \
  --benchmark_out=baseline.json --benchmark_out_format=json
./build/bin/database_benchmark_tests \
  --benchmark_repetitions=3 --benchmark_min_time=0.05s
```

### 지속적 성능 회귀 감지

자동화된 CI 워크플로우(`.github/workflows/benchmarks.yml` 및 `.github/workflows/performance-regression.yml`)가 벤치마크를 실행하고 [docs/performance/BASELINE.kr.md](performance/BASELINE.kr.md)에 정의된 `<5%` 회귀 임계값을 검사합니다.

---

- **전체 기준선 메트릭**: [performance/BASELINE.kr.md](performance/BASELINE.kr.md)
- **상세 기능 문서**: [FEATURES.kr.md](FEATURES.kr.md)
- **프로덕션 품질**: [PRODUCTION_QUALITY.kr.md](PRODUCTION_QUALITY.kr.md)
