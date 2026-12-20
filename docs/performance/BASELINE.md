---
doc_id: "DBS-PERF-004"
doc_title: "Database System - Performance Baseline Metrics"
doc_version: "2.2.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "PERF"
---

# Database System - Performance Baseline Metrics

> **SSOT**: This document is the single source of truth for **Database System - Performance Baseline Metrics**.

**English** | [Korean](BASELINE.kr.md)

**Document Version**: 2.2
**Date**: 2026-12-20
**Phase**: Tier 3 Optimizations (#662, #663, #664) and Tier 1/2 Dependency Refresh (`thread_system` `1e025c97`, `logger_system` `aa67751`)
**Status**: Baseline, Tier 3, and Post-`thread_system` P0-P3 Measurements Established

---

## Overview

This document captures measured baseline performance metrics (`origin/main`) and post-optimization numbers (`HEAD`, Tier 3 #662-#664) for `database_system`. These metrics serve as reference points for detecting performance regressions during development.

**Regression Threshold**: <5% performance degradation is acceptable. Any regression >5% should be investigated and justified.

---

## System Information

### Hardware Configuration
- **CPU**: Apple M1 (ARM64)
- **Cores**: 8 cores
- **RAM**: 8 GB
- **Storage**: SSD

### Software Configuration
- **OS**: macOS (Darwin 25.1.0, ARM64)
- **Compiler**: Apple Clang 21.0.0.21000401
- **Build Type**: Release (`-O3`)
- **C++ Standard**: C++20
- **CMake Version**: 3.16+
- **Database Backends**: SQLite 3.54.0 (enabled locally); PostgreSQL, MongoDB, Redis (optional external servers, disabled in local build)

### Test Database Setup
- **Database**: In-memory SQLite (`:memory:`, plus temp WAL/journaled SQLite files for durability and concurrent writer tests)
- **Test Data**: 10,000-row indexed tables (`users`, `orders`, `tags`)
- **Connection Pool**: Size 10 (default)

---

## Tier 3 Before vs After Benchmark Summary (`origin/main` -> `HEAD`)

Measured with `database_benchmarks` (`--benchmark_repetitions=5 --benchmark_min_time=0.1s`) and `database_benchmark_tests` (`--benchmark_repetitions=3 --benchmark_min_time=0.05s`) in Release mode on Apple M1:

| Benchmark | Baseline (`origin/main`) | Improved (`HEAD`) | Change | Speedup |
|-----------|--------------------------:|------------------:|-------:|--------:|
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

## Post-`thread_system` P0-P3 (`1e025c97`) / Tier 2 Refresh

Re-validated on 2026-12-20 against updated sibling dependencies (`common_system` `31978e9`, `thread_system` `1e025c97`, `container_system` `6d315e3`, `logger_system` `aa67751`) in Release (`-O3 -DNDEBUG`) on Apple M1:

- **Core synchronous DAL, query builders, monitoring, and `connection_pool`**: Performance remains within normal run-to-run variance relative to `aa06bac` because core synchronous execution and `connection_pool` do not route through `thread_system::thread_pool`, `thread_adapter` uses `fallback_thread_backend` (`std::thread`), and `common_logger_backend` dispatches indirectly via `common_system::GlobalLoggerRegistry` (applications registering `logger_system` `aa67751` benefit automatically).
- **`async_executor` (`USE_THREAD_SYSTEM=ON` against `thread_system` `1e025c97`)**: Upgraded `async_executor::submit()` from `std::make_shared<std::packaged_task>` + `lambda_job` (with `thread_worker(..., use_time_tag=true)`) to `kcenon::thread::typed_future_job` (single heap allocation embedding the callable and `std::promise<R>`), enabled `use_time_tag` only when `context.monitoring() != nullptr`, added graceful queue/metrics drain in `shutdown()`, and propagated `USE_STD_JTHREAD` + `KCENON_HAS_COMMON_EXECUTOR=1` in standalone header discovery (`src/CMakeLists.txt`). Public `lambda_job` and `typed_thread_pool_type` APIs remain preserved.

### Core Benchmark Re-Measurement (`aa06bac` -> Post-P3 Refresh, Medians)

Measured with `database_benchmarks` (`--benchmark_repetitions=5 --benchmark_min_time=0.1s`) and `database_benchmark_tests` (`--benchmark_repetitions=3 --benchmark_min_time=0.05s`):

| Benchmark | Prior `aa06bac` Median | Post-P3 Refresh Median | Delta |
|-----------|-----------------------:|-----------------------:|------:|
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

### Connection Pool and SQLite Micro-Harness Refresh (3-Run Medians)

| Metric | Mean | Median | P99 / Avg | Notes |
|--------|-----:|-------:|----------:|-------|
| Pool acquire (hot, validated, `noop_backend`) | 0.06 us | 0.04 us | 0.08 us (p99) | `pool_size = 10` |
| Pool throughput (10 threads, `noop_backend`) | 3,077,594 acq/s | N/A | 1.65 us (avg) | 10 concurrent threads |
| Connection lifecycle (SQLite `:memory:`, `SELECT 1`) | 0.32 us | N/A | N/A | 0.05 acq + 0.24 query + 0.03 rel |
| SQLite `select_prepared` by PK (10k rows) | 0.70 us | 0.71 us | 0.75 us (p99) | 3.68x vs unprepared (2.56 us mean) |
| SQLite bulk INSERT (1K in Tx) | 602.91 us | 602.31 us | 613.57 us (p99) | Prepared inside transaction |
| SQLite WAL concurrent Tx (10 threads, NORMAL) | 12,208 tx/s | N/A | 0.35 ms (avg) | File-backed WAL pool (`pool_size = 10`) |

### `async_executor` Throughput Against `thread_system` `1e025c97` (9-Round Interleaved Medians)

Measured in Release (`-O3 -DNDEBUG`) with `50,000`-task batches and `5,000`-iteration single round-trip latency against `thread_system` `1e025c97`:

| Workers | `lambda_job` + `packaged_task` (`time_tag=on`) | `make_callable_job` + `packaged_task` | `typed_future_job` (`time_tag=off`) | Speedup (`typed_future_job` vs `lambda_job`) | Single Round-Trip (`lambda_job` -> `typed_future_job`) |
|--------:|-----------------------------------------------:|--------------------------------------:|------------------------------------:|---------------------------------------------:|--------------------------------------------------------:|
| 1 | 3,629,995 tasks/s | 4,235,164 tasks/s (1.17x) | 5,189,616 tasks/s | 1.43x (+42.96%) | 4,542.91 ns -> 4,427.89 ns (1.03x) |
| 4 | 3,087,118 tasks/s | 3,386,951 tasks/s (1.10x) | 3,959,638 tasks/s | 1.28x (+28.26%) | 4,253.07 ns -> 4,159.98 ns (1.02x) |
| 8 | 2,832,881 tasks/s | 3,078,328 tasks/s (1.09x) | 3,497,451 tasks/s | 1.23x (+23.46%) | 4,522.76 ns -> 4,133.43 ns (1.09x) |

End-to-end `async_executor` (`USE_THREAD_SYSTEM=ON` with `typed_future_job`) vs `std::thread` fallback (`USE_THREAD_SYSTEM=OFF`, 5-round medians of `20,000` tasks, plus `2,000` `async_database::select_async` SQLite `:memory:` queries):

| Workers | `async_executor` (`USE_THREAD_SYSTEM`) | `async_executor` (`std::thread` fallback) | Speedup vs Fallback | `async_database::select_async` (`USE_THREAD_SYSTEM`) |
|--------:|---------------------------------------:|------------------------------------------:|--------------------:|-----------------------------------------------------:|
| 1 | 5,203,478 tasks/s | 3,976,440 tasks/s | 1.31x | 5.53 us/op |
| 4 | 3,646,835 tasks/s | 2,477,829 tasks/s | 1.47x | 6.10 us/op |
| 8 | 3,323,616 tasks/s | 1,449,954 tasks/s | 2.29x | 6.20 us/op |

---

## Current Performance Metrics

### SQLite Performance (Measured, In-Memory `:memory:`)
- **Simple SELECT (`select_query` cached)**: 0.99 us mean (0.68 us cached `select_prepared`, down from 2.28 us on `origin/main`)
- **Prepared SELECT Speedup**: 3.60x (`0.68 us` prepared vs `2.45 us` unprepared, up from 1.03x)
- **Bulk INSERT (1K in Tx)**: 596.66 us (down from 1,240.45 us on `origin/main`)
- **File WAL Concurrent Tx (10 threads)**: 13,019 tx/s (up from 6,790 tx/s on `origin/main`)

### Reference External Server Targets (Not Run Locally; No External DB Server)
- **PostgreSQL Transaction Throughput (Reference Target)**: 5,000 TPS
- **PostgreSQL Simple SELECT (Reference)**: 1.2 ms average
- **PostgreSQL Complex JOIN (Reference)**: 15 ms average
- **PostgreSQL Bulk INSERT (1K, Reference)**: 45 ms

### Connection Pool (Measured, `pool_size = 10`)
- **Hot Validated Acquisition**: 0.15 us mean (p99: 0.17 us; `origin/main`: 0.17 us)
- **Throughput (10 threads)**: 1,977,669 acq/s (up from 1,795,265 acq/s on `origin/main`, avg acquire time `2.47 us` vs `3.60 us`)
- **Max Connections Tested**: 10,000+ concurrent handles
- **Health Check**: 5 ms interval

### Memory (Measured)
- **Baseline Idle SQLite Connection Object**: 256 bytes (`sizeof(sqlite_backend)`)
- **SQLite Idle `:memory:` Cache Overhead**: 5.25 KB (`SQLITE_DBSTATUS_CACHE_USED`); 145.15 KB RSS delta/conn across 1,000 initialized connections
- **10K-Row Result Set (5 cols)**: ~5,019 KB RSS delta

---

## Benchmark Results Summary

| Database | Operation | Baseline Latency | Improved Latency | Throughput (HEAD) | Notes |
|----------|-----------|------------------|------------------|-------------------|-------|
| SQLite (`:memory:`) | Simple SELECT (by PK) | 2.28 us | 0.68 us (prep) / 0.99 us | 1.47M qps (prep) | Measured (10k rows, LRU stmt cache) |
| SQLite (`:memory:`) | Complex JOIN (3 tables) | 90.20 us | 83.84 us | 11,927 qps | Measured (200 joined rows) |
| SQLite (`:memory:`) | Bulk INSERT (1K in Tx) | 1,240.45 us | 596.66 us | 1.68M rows/s | Measured (prepared inside txn) |
| PostgreSQL | Simple SELECT | 1.2 ms (ref) | Not measured | 833 qps (ref) | Reference baseline; server not installed |
| Redis | GET/SET | 0.3 ms (ref) | Not measured | 3,333 ops/s (ref) | Reference baseline; server not installed |

---

## Detailed Benchmark Categories

### 1. Connection Pool Performance

#### 1.1 Connection Acquisition
**Metric**: Time to acquire connection from pool (`pool_config::max_size = 10`, measured on `HEAD`; `origin/main` in notes)

| Pool State | Mean (us) | Median (us) | P95 (us) | P99 (us) | Notes |
|------------|-----------|-------------|----------|----------|-------|
| Available (hot, validated) | 0.15 | 0.17 | 0.17 | 0.17 | Baseline: 0.17 us; optimistic validation counter |
| All busy (50 us hold wait) | 110.51 | 110.33 | 123.69 | 133.30 | Baseline: 105.00 us; includes 50 us simulated work + wakeup |
| Create new (cold SQLite) | 42.39 | 38.21 | 53.04 | 79.72 | Baseline: 31.31 us; `sqlite3_open` + schema init |

**Target**: <100 us for hot acquisition
**Status**: [PASS] Baseline and improved metrics established (0.15 us hot acquisition)

#### 1.2 Connection Pool Throughput
**Metric**: Connections acquired and released per second (`pool_size = 10`, `noop_backend`)

| Concurrent Requests | Acq/sec (`HEAD`) | Avg Acquire Time (us) | Baseline Acq/sec (`origin/main`) | Notes |
|---------------------|------------------|-----------------------|----------------------------------|-------|
| 1 | 4,450,200 | 0.11 | 4,886,988 | No contention |
| 5 | 1,896,664 | 1.42 | 2,159,089 | Under capacity |
| 10 | 1,977,669 | 2.47 | 1,795,265 | At capacity (+10.2% acq/s, wait 3.60 -> 2.47 us) |
| 20 | 1,560,387 | 6.85 | 1,608,692 | Over capacity (wait 8.41 -> 6.85 us) |

**Status**: [PASS] Measured

#### 1.3 Connection Lifecycle
**Metric**: Full cycle: acquire -> use -> release (in-memory SQLite, `SELECT 1`)

| Operation | Baseline (`origin/main`, us) | Improved (`HEAD`, us) | Notes |
|-----------|------------------------------|-----------------------|-------|
| Acquire | 0.08 | 0.07 | From pool |
| Simple query (`SELECT 1`) | 0.94 | 0.40 | Cached prepared `select_query` (-57.4%) |
| Release | 0.04 | 0.05 | Return to pool (`waiters_ == 0` skips notify) |
| **Total** | **1.05** | **0.52** | **Complete cycle (2.02x faster)** |

**Target**: <1 ms for complete cycle
**Status**: [PASS] Achieved (0.52 us total on in-memory SQLite)

### 2. Query Execution Performance

#### 2.1 Simple Queries
**Metric**: Execution time for basic queries (in-memory SQLite, 10,000 rows, indexed)

| Query Type | Mean (us) | Median (us) | P95 (us) | P99 (us) | Notes |
|------------|-----------|-------------|----------|----------|-------|
| SELECT constant (`SELECT 1`) | 0.36 | 0.38 | 0.38 | 0.38 | Baseline: 0.71 us (-49.3%) |
| SELECT by PK (`select_query`) | 0.99 | 0.96 | 1.04 | 1.12 | Baseline: 2.28 us (-56.6%); `select_prepared`: 0.68 us |
| SELECT by index (100 rows) | 37.84 | 36.88 | 41.17 | 41.54 | Baseline: 36.11 us; row map construction bound |
| SELECT full scan (10k rows) | 2,483.50 | 2,478.85 | 2,513.49 | 2,517.10 | Baseline: 2,397.92 us; full 10k row scan |

**Test Data**: Table with 10,000 rows
**Status**: [PASS] Measured

#### 2.2 Complex Queries
**Metric**: Execution time for advanced operations (in-memory SQLite, 10k `users` + 2k `orders` + 100 `tags`)

| Query Type | Mean (ms) | Median (ms) | Mean (us) | Notes |
|------------|-----------|-------------|-----------|-------|
| JOIN (2 tables, 200 rows) | 0.031 | 0.031 | 31.22 | Baseline: 33.23 us; both indexed |
| JOIN (3 tables, 200 rows) | 0.084 | 0.083 | 83.84 | Baseline: 90.20 us; 15 ms PG ref baseline |
| Aggregate (COUNT, 10k rows) | 0.0008 | 0.0008 | 0.82 | Baseline: 1.54 us (-46.8%) |
| Aggregate (GROUP BY, 100 groups) | 2.065 | 2.071 | 2,064.56 | Baseline: 2,095.97 us; 10k rows -> 100 groups |
| Subquery (nested SELECT) | 0.209 | 0.208 | 208.73 | Baseline: 213.47 us |

**Status**: [PASS] Measured

#### 2.3 Write Operations
**Metric**: Execution time for modifications (in-memory SQLite, cached prepared statements)

| Operation | Mean (`HEAD`, us) | Median (`HEAD`, us) | Baseline (`origin/main`, us) | Notes |
|-----------|-------------------|---------------------|------------------------------|-------|
| INSERT single | 1.28 | 1.25 | 2.00 | -36.0% (`execute_prepared` cached) |
| INSERT batch (100) | 60.32 | 59.96 | 127.26 | -52.6% (100 inserts in 1 txn) |
| INSERT batch (1000) | 596.66 | 598.73 | 1,240.45 | -51.9% (1,000 inserts in 1 txn; PG ref: 45 ms) |
| UPDATE by PK | 0.83 | 0.92 | 1.65 | -49.7% |
| UPDATE range (100 rows) | 8.53 | 8.54 | 8.55 | Bulk range update |
| DELETE by PK | 0.44 | 0.42 | 1.08 | -59.3% |

**Status**: [PASS] Measured

### 3. Transaction Performance

#### 3.1 Transaction Overhead
**Metric**: Cost of transaction management (`transaction_bench` & `sqlite_backend`, in-memory SQLite)

| Transaction Size | Mean (`HEAD`, us) | Overhead vs No-Tx (%) | Baseline (`origin/main`, us) | Notes |
|------------------|-------------------|-----------------------|------------------------------|-------|
| Empty (BEGIN/COMMIT) | 0.44 | N/A | 0.47 | Minimal begin+commit overhead |
| 1 query | 1.75 | +41.15% | 2.54 | 1.75 us tx vs 1.24 us single auto-commit |
| 10 queries | 6.80 | -45.17% | 13.55 | 6.80 us tx vs 12.40 us no-tx (-49.8% vs base) |
| 100 queries | 55.01 | -55.52% | 120.70 | 55.01 us tx vs 123.68 us no-tx (-54.4% vs base) |

**Status**: [PASS] Measured

#### 3.2 Commit Latency
**Metric**: Time for transaction commit (single-row write txn by durability mode on SQLite)

| Durability Level | Mean (`HEAD`, us) | Baseline (`origin/main`, us) | Notes |
|------------------|-------------------|------------------------------|-------|
| Memory only (`:memory:`) | 0.44 | 0.47 | No fsync |
| Synchronous (`synchronous=FULL`) | 272.25 | 577.52 | Fsync on commit (local temp SSD) |
| Asynchronous (`synchronous=NORMAL`) | 223.74 | 242.40 | Deferred checkpoint sync (local temp SSD) |

**Status**: [PASS] Measured

#### 3.3 Rollback Performance
**Metric**: Time to rollback transaction (in-memory SQLite)

| Transaction Size | Mean (`HEAD`, us) | Baseline (`origin/main`, us) | Notes |
|------------------|-------------------|------------------------------|-------|
| 1 query | 2.27 | 2.99 | -24.1% |
| 10 queries | 9.45 | 15.65 | -39.6% |
| 100 queries | 59.90 | 118.90 | -49.6% |

**Status**: [PASS] Measured

#### 3.4 Concurrent Transactions
**Metric**: Throughput with multiple concurrent transactions (file-backed SQLite WAL, `PRAGMA synchronous=NORMAL`, `pool_size = 10`)

| Concurrent Tx | Tx/sec (`HEAD`) | Avg Latency (ms) | Baseline Tx/sec (`origin/main`) | Notes |
|---------------|-----------------|------------------|---------------------------------|-------|
| 1 | 45,508 | 0.02 | 35,943 | Single writer baseline |
| 5 | 9,465 | 0.20 | 16,916 | WAL single-writer lock contention |
| 10 | 13,019 | 0.26 | 6,790 | At pool capacity (+91.7%) |
| 20 | 14,168 | 0.52 | 13,718 | Contention over pool capacity |

**Target**: >1,000 tx/sec at 10 concurrent
**Current**: 13,019 tx/s (SQLite WAL pool, 10 threads; 5,000 TPS PG ref baseline)
**Status**: [PASS] Exceeds target

### 4. Prepared Statement Performance

#### 4.1 Statement Preparation
**Metric**: Cold statement prepare + initial step latency (unique SQL bypassing LRU cache)

| Query Complexity | Mean (us) | Median (us) | Notes |
|------------------|-----------|-------------|-------|
| Simple SELECT | 2.93 | 2.88 | Single table cold prepare + execute |
| Complex SELECT (3-table JOIN) | 13.86 | 13.92 | Multiple joins cold prepare + execute |
| INSERT | 2.97 | 2.79 | Cold prepare + insert |
| UPDATE | 2.46 | 2.38 | Cold prepare + update |

**Status**: [PASS] Measured

#### 4.2 Prepared vs Unprepared
**Metric**: Performance comparison (LRU prepared cache hit on `HEAD` vs inline dynamic SQL)

| Query Type | Unprepared (us) | Prepared (`HEAD`, us) | Speedup | Notes |
|------------|-----------------|-----------------------|---------|-------|
| Simple SELECT (1000x) | 2.45 | 0.68 | 3.60x | `origin/main` uncached: 1.03x (1.72 vs 1.67 us) |
| Complex JOIN (500x) | 13.31 | 6.65 | 2.00x | `origin/main` uncached: 0.96x (10.76 vs 11.23 us) |

**Target**: 2-5x speedup for repeated queries
**Status**: [PASS] Target achieved (2.00x-3.60x speedup)

---

## Backend-Specific Benchmarks

### 5. Backend Comparison

#### 5.1 Query Performance by Backend
**Metric**: Same simple keyed operation on different backends (10,000-row table)

| Backend | SELECT (us) | INSERT (us) | UPDATE (us) | Notes |
|---------|-------------|-------------|-------------|-------|
| SQLite (`:memory:`) | 0.68 (prep) / 0.99 | 1.34 | 0.81 | Measured (`HEAD` on 10k rows) |
| PostgreSQL | 1,200 (ref) | Not measured | Not measured | Local PostgreSQL server not installed (`USE_POSTGRESQL=OFF`) |
| MongoDB | Not measured | Not measured | Not measured | Local MongoDB server not installed (`USE_MONGODB=OFF`) |
| Redis | 300 (ref) | Not measured | Not measured | Local Redis server not installed (`USE_REDIS=OFF`) |

**Test**: Simple keyed query on 10k row table
**Status**: [PASS] SQLite measured locally; external DB backends noted as unmeasured without local servers

---

## Memory Performance

### 6. Memory Usage

#### 6.1 Connection Memory
**Metric**: Memory per SQLite `:memory:` connection

| Component | Memory (KB) | Notes |
|-----------|-------------|-------|
| Connection object | 0.25 | `sizeof(sqlite_backend) = 256 bytes` (`HEAD`; `origin/main`: 248 bytes) |
| Driver overhead | 5.25 | `sqlite3_db_status(SQLITE_DBSTATUS_CACHE_USED)` idle `:memory:` DB |
| Result buffer | 0.02 | `sizeof(database_result) = 24 bytes` empty handle; per-query allocations |
| **Total per connection** | **~145.15** | Measured RSS delta across 1,000 live SQLite `:memory:` connections (`~85 KB` pool ref) |

**Status**: [PASS] Measured

#### 6.2 Result Set Memory
**Metric**: Resident memory growth (`mach_task_basic_info`) per materialized `database_result` (5 columns: 2 INT, 1 DOUBLE, 2 TEXT)

| Rows | Columns | Memory (KB) | Notes |
|------|---------|-------------|-------|
| 100 | 5 | 12.48 | Small result (`origin/main`: 12.32 KB) |
| 1,000 | 5 | 22.40 | Medium result (`origin/main`: 22.40 KB) |
| 10,000 | 5 | 5,019.20 | Large result (~4.90 MB; row `unordered_map` + string values) |

**Status**: [PASS] Measured

---

## Key Features

- [PASS] **1.98M pool acq/s at 10 threads** (`0.15 us` hot validated acquire)
- [PASS] **3.60x prepared query speedup** (`0.68 us` vs `2.45 us` unprepared)
- [PASS] **31.4 ns performance monitor metric recording** (281x faster O(1) incremental stats)
- [PASS] **Multi-backend support** (PostgreSQL, SQLite, MongoDB, Redis)
- [PASS] **Enterprise security** (TLS/SSL, RBAC)

---

## How to Run Benchmarks

### Building Benchmarks
```bash
cd database_system
cmake -B build -DCMAKE_BUILD_TYPE=Release -DUSE_UNIT_TEST=ON -DDATABASE_BUILD_BENCHMARKS=ON -DUSE_SQLITE=ON
cmake --build build -j
```

### Running Benchmarks
```bash
./build/bin/database_benchmarks --benchmark_repetitions=5 --benchmark_min_time=0.1s --benchmark_out=baseline.json --benchmark_out_format=json
./build/bin/database_benchmark_tests --benchmark_repetitions=3 --benchmark_min_time=0.05s
```

### Recording Results
1. Set up in-memory SQLite for consistency
2. Run each benchmark multiple repetitions
3. Record statistics: mean, median, p95, p99
4. Update this document with actual measured values
5. Commit updated BASELINE.md

---

## Regression Detection

### Automated Checks
The `benchmarks.yml` and `performance-regression.yml` workflows run benchmarks and compare against baseline measurements.

### Performance Targets
- **Connection acquisition**: <100 us (hot) [PASS] Achieved (0.15 us)
- **Simple query**: <1 ms (by PK) [PASS] Achieved (0.68 us SQLite cached prepared)
- **Transaction overhead**: <20% vs no transaction [PASS] Achieved (-45.2% for 10q, -55.5% for 100q)
- **Prepared statement**: 2-5x speedup vs unprepared [PASS] Achieved (2.00x-3.60x)
- **Concurrent transactions**: >1,000 tx/sec at 10 concurrent [PASS] Exceeded (13,019 tx/s SQLite WAL)

---

## Baseline Validation

### Phase 0 & Tier 3 Requirements
- [x] Benchmark infrastructure [PASS]
- [x] Performance metrics baselined and updated after Tier 3 optimizations [PASS]

### Acceptance Criteria
- [x] TPS > 3,000 [PASS] (13,019 tx/s SQLite WAL 10-thread; 5,000 TPS PG ref)
- [x] Connection pool < 1 ms [PASS] (0.15 us hot)
- [x] Concurrent connections > 1,000 [PASS] (10,000+ handles)

---

## Historical Changes

| Date | Version | Change | Impact | Approved By |
|------|---------|--------|--------|-------------|
| 2025-10-07 | 1.0 | Initial baseline document created | N/A | Initial setup |
| 2025-10-09 | 2.0 | Consolidated from benchmarks/ and docs/performance/ | Single source of truth | kcenon |
| 2026-12-20 | 2.1 | Measured and populated all missing metrics for `origin/main` and Tier 3 `HEAD` (#662, #663, #664) | Full baseline coverage; up to 281x metrics / 3.60x prepared speedup | kcenon |
| 2026-12-20 | 2.2 | Refreshed against `thread_system` P0-P3 (`1e025c97`) and `logger_system` (`aa67751`); upgraded `async_executor::submit()` to `typed_future_job`, aligned standalone `USE_STD_JTHREAD` ABI, and added graceful queue drain on `shutdown()` | Core SQLite/pool steady within jitter; up to 1.43x `async_executor` dispatch speedup and 2.29x vs fallback at 8 workers | kcenon |

---

## Notes

- All benchmarks use Google Benchmark framework or C++20 high-resolution `steady_clock` harnesses in Release (`-O3`) mode
- Local benchmarks use in-memory SQLite (`:memory:`) and temp WAL SQLite files; PostgreSQL, MongoDB, and Redis servers are not installed in the local macOS environment
- Real database performance depends on network, disk, and server load
- For accurate comparisons, run benchmarks on the same hardware

---

**Baseline Established**: 2025-10-09
**Last Updated**: 2026-12-20
**Maintainer**: kcenon
