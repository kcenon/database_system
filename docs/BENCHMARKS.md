---
doc_id: "DBS-PERF-002"
doc_title: "Database System Performance Benchmarks"
doc_version: "2.0.0"
doc_date: "2026-12-20"
doc_status: "Released"
project: "database_system"
category: "PERF"
---

# Database System Performance Benchmarks

> **SSOT**: This document is the single source of truth for **Database System Performance Benchmarks**.

> **Language:** **English** | [한국어](BENCHMARKS.kr.md)

**Last Updated**: 2026-12-20
**Version**: 2.0.0
**Authoritative Baseline**: [docs/performance/BASELINE.md](performance/BASELINE.md) (`v2.2.0`)

This document summarizes reproducible benchmark results for `database_system` synchronized with the `2026-12-20` `v2.2.0` measurement baseline (`#662`, `#663`, `#664`, and `thread_system` P0-P3 `1e025c97`).

---

## Table of Contents

- [Executive Summary](#executive-summary)
- [Core Benchmark Results](#core-benchmark-results)
- [Connection Pool Performance](#connection-pool-performance)
- [async_executor Performance](#async_executor-performance)
- [Query and Transaction Performance (SQLite)](#query-and-transaction-performance-sqlite)
- [External Database Reference Targets](#external-database-reference-targets)
- [Memory Usage](#memory-usage)
- [Benchmark Methodology](#benchmark-methodology)

---

## Executive Summary

### Key Performance Highlights (Measured on Apple M1, Release `-O3`)

| Metric | Measured Result | Baseline / Comparison | Speedup |
|--------|----------------:|----------------------:|--------:|
| **`BM_QueryMetricsRecording`** | **31.42 ns** (`32.09 ns` post-P3) | 8,829.00 ns (`origin/main`) | **281.0x** |
| **`SQLite_SingleSelect`** | **692.60 ns** (`686.48 ns` post-P3) | 2,234.65 ns (`origin/main`) | **3.23x** |
| **Connection Pool Hot Acquire** | **0.04 us median** (`0.06 us` mean) | `pool_size = 10` (`noop_backend`) | **3.08M acq/s (10T)** |
| **SQLite Prepared SELECT (`select_prepared`)** | **0.70 us mean** (`0.71 us` median) | 2.56 us unprepared (10k rows) | **3.68x** |
| **SQLite WAL Concurrent Tx (10T)** | **12,208 - 13,019 tx/s** | 6,790 tx/s (`origin/main`) | **1.92x** |
| **`async_executor` (`typed_future_job`, 1w)** | **5,189,616 tasks/s** | 3,629,995 tasks/s (`lambda_job`) | **1.43x** |
| **`async_executor` vs `std::thread` (8w)** | **3,323,616 tasks/s** | 1,449,954 tasks/s (fallback) | **2.29x** |

### Test Platform Summary

- **CPU**: Apple M1 (ARM64, 8 cores)
- **RAM**: 8 GB
- **OS**: macOS (Darwin 25.1.0, ARM64)
- **Compiler**: Apple Clang 21.0.0.21000401 (`-O3 -DNDEBUG`, C++20)
- **Measured Local Engine**: SQLite 3.54.0 (`:memory:` and temp WAL files)
- **Sibling Ecosystem Pins**: `common_system` `31978e9`, `thread_system` `1e025c97`, `container_system` `6d315e3`, `logger_system` `aa67751`

---

## Core Benchmark Results

Measured with `database_benchmarks` (`--benchmark_repetitions=5 --benchmark_min_time=0.1s`) and `database_benchmark_tests` (`--benchmark_repetitions=3 --benchmark_min_time=0.05s`):

| Benchmark | `origin/main` Baseline | Tier 3 `HEAD` | Post-P3 Refresh Median | Speedup vs Baseline |
|-----------|-----------------------:|--------------:|-----------------------:|--------------------:|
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

## Connection Pool Performance

`kcenon::database::core::pool::connection_pool` (`#568`) provides bounded, thread-safe pooling with RAII `pooled_connection` leases.

### Micro-Harness Refresh (3-Run Medians, `pool_size = 10`)

| Metric | Mean | Median | P99 / Avg | Notes |
|--------|-----:|-------:|----------:|-------|
| Pool acquire (hot, validated, `noop_backend`) | 0.06 us | 0.04 us | 0.08 us (p99) | Optimistic validation |
| Pool throughput (10 threads, `noop_backend`) | 3,077,594 acq/s | N/A | 1.65 us (avg wait) | 10 concurrent threads |
| Connection lifecycle (SQLite `:memory:`, `SELECT 1`) | 0.32 us | N/A | N/A | 0.05 us acq + 0.24 us query + 0.03 us rel |

### Contention Scaling (`pool_size = 10`, `noop_backend`)

| Concurrent Threads | Acq/sec (`HEAD`) | Avg Acquire Time (us) | `origin/main` Acq/sec |
|-------------------:|-----------------:|----------------------:|----------------------:|
| 1 | 4,450,200 | 0.11 | 4,886,988 |
| 5 | 1,896,664 | 1.42 | 2,159,089 |
| 10 | 1,977,669 | 2.47 | 1,795,265 |
| 20 | 1,560,387 | 6.85 | 1,608,692 |

---

## `async_executor` Performance

Measured in Release (`-O3 -DNDEBUG`) with `50,000`-task batches and `5,000`-iteration single round-trip latency against `thread_system` `1e025c97` (9-round interleaved medians):

| Workers | `lambda_job` + `packaged_task` | `make_callable_job` + `packaged_task` | `typed_future_job` (`time_tag=off`) | Speedup (`typed_future_job` vs `lambda_job`) | Single Round-Trip |
|--------:|-------------------------------:|--------------------------------------:|------------------------------------:|---------------------------------------------:|------------------:|
| 1 | 3,629,995 tasks/s | 4,235,164 tasks/s | 5,189,616 tasks/s | 1.43x (+42.96%) | 4,542.91 -> 4,427.89 ns |
| 4 | 3,087,118 tasks/s | 3,386,951 tasks/s | 3,959,638 tasks/s | 1.28x (+28.26%) | 4,253.07 -> 4,159.98 ns |
| 8 | 2,832,881 tasks/s | 3,078,328 tasks/s | 3,497,451 tasks/s | 1.23x (+23.46%) | 4,522.76 -> 4,133.43 ns |

End-to-end `async_executor` (`USE_THREAD_SYSTEM=ON`) vs `std::thread` fallback (`USE_THREAD_SYSTEM=OFF`, 5-round medians of `20,000` tasks) plus `2,000` `async_database::select_async` SQLite `:memory:` queries:

| Workers | `async_executor` (`USE_THREAD_SYSTEM`) | `async_executor` (`std::thread` fallback) | Speedup vs Fallback | `async_database::select_async` |
|--------:|---------------------------------------:|------------------------------------------:|--------------------:|-------------------------------:|
| 1 | 5,203,478 tasks/s | 3,976,440 tasks/s | 1.31x | 5.53 us/op |
| 4 | 3,646,835 tasks/s | 2,477,829 tasks/s | 1.47x | 6.10 us/op |
| 8 | 3,323,616 tasks/s | 1,449,954 tasks/s | 2.29x | 6.20 us/op |

---

## Query and Transaction Performance (SQLite)

Measured on 10,000-row indexed tables (`:memory:` and temp WAL files):

| Operation | Mean (`HEAD`) | Median (`HEAD`) | `origin/main` Baseline | Notes |
|-----------|--------------:|----------------:|-----------------------:|-------|
| `SELECT 1` (constant) | 0.36 us | 0.38 us | 0.71 us | -49.3% |
| `SELECT` by PK (`select_query`) | 0.99 us | 0.96 us | 2.28 us | LRU prepared cache |
| `select_prepared` by PK (refresh) | 0.70 us | 0.71 us | 2.56 us (unprep) | 3.68x vs unprepared |
| `JOIN` (3 tables, 200 rows) | 83.84 us | 83.00 us | 90.20 us | Indexed join |
| `INSERT` single (cached prepared) | 1.28 us | 1.25 us | 2.00 us | -36.0% |
| Bulk `INSERT` (1K in Tx) | 596.66 us | 598.73 us | 1,240.45 us | 602.91 us in refresh |
| SQLite WAL concurrent Tx (10T) | 12,208 - 13,019 tx/s | N/A | 6,790 tx/s | `PRAGMA synchronous=NORMAL` |

---

## External Database Reference Targets

PostgreSQL, MongoDB (experimental), and Redis (experimental) servers are not installed in the local macOS measurement environment; the numbers below are reference targets only (MySQL was removed in `#418`):

| Backend | Operation | Reference Target | Local Measurement Status |
|---------|-----------|-----------------:|--------------------------|
| PostgreSQL | Simple SELECT | 1.2 ms (833 qps) | Not measured locally (no PG server) |
| PostgreSQL | Transaction Throughput | 5,000 TPS | Not measured locally (no PG server) |
| PostgreSQL | Bulk INSERT (1K) | 45 ms | Not measured locally (no PG server) |
| MongoDB (Experimental) | Document CRUD | Not measured | Not measured locally (`USE_MONGODB=OFF`) |
| Redis (Experimental) | GET / SET | 0.3 ms (3,333 ops/s) | Not measured locally (`USE_REDIS=OFF`) |

---

## Memory Usage

| Component | Measured Size | Notes |
|-----------|--------------:|-------|
| `sizeof(sqlite_backend)` | 256 bytes | Idle SQLite backend object |
| SQLite `:memory:` cache overhead | 5.25 KB | `SQLITE_DBSTATUS_CACHE_USED` |
| Live SQLite `:memory:` connection RSS | ~145.15 KB / conn | Averaged over 1,000 live connections |
| `database_result` (100 rows, 5 cols) | 12.48 KB | `mach_task_basic_info` RSS delta |
| `database_result` (1,000 rows, 5 cols) | 22.40 KB | `mach_task_basic_info` RSS delta |
| `database_result` (10,000 rows, 5 cols) | 5,019.20 KB | `mach_task_basic_info` RSS delta |

---

## Benchmark Methodology

### Building and Running Benchmarks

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

### Continuous Performance Regression Detection

Automated CI workflows (`.github/workflows/benchmarks.yml` and `.github/workflows/performance-regression.yml`) run benchmarks and check against the `<5%` regression threshold documented in [docs/performance/BASELINE.md](performance/BASELINE.md).

---

- **Full Baseline Metrics**: [performance/BASELINE.md](performance/BASELINE.md)
- **Feature Details**: [FEATURES.md](FEATURES.md)
- **Production Quality**: [PRODUCTION_QUALITY.md](PRODUCTION_QUALITY.md)
