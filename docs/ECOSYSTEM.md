---
doc_id: "DBS-GUID-025"
doc_title: "Database System Ecosystem Guide"
doc_version: "2.0.0"
doc_date: "2026-12-22"
doc_status: "Released"
project: "database_system"
category: "INTR"
---

# Ecosystem Integration

## Position in kcenon Ecosystem

- **Tier:** 3 (Observability & Data)
- **Lifecycle Status:** `active`
- **Role:** Multi-backend C++20 database abstraction layer supporting PostgreSQL, SQLite, MongoDB (experimental), and Redis (experimental) with an ORM framework, immutable query builders, and built-in thread-safe `connection_pool` (`#568`).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/diagrams/ecosystem-self-dark.svg">
  <img src="assets/diagrams/ecosystem-self.svg" alt="kcenon Ecosystem Dependency Topology highlighting database_system">
</picture>

## Dependencies

| System | Requirement | Purpose |
|--------|-------------|---------|
| [common_system](https://github.com/kcenon/common_system) | Required (`KCENON_WITH_COMMON_SYSTEM=ON`) | `Result<T>` error handling, `ILogger` / `IMonitor` shared interfaces |
| [thread_system](https://github.com/kcenon/thread_system) | Optional (`KCENON_WITH_THREAD_SYSTEM=ON`) | Thread pool for asynchronous database operations |
| [container_system](https://github.com/kcenon/container_system) | Optional (`KCENON_WITH_CONTAINER_SYSTEM=ON`) | Type-safe data containers and BLOB serialization |
| [logger_system](https://github.com/kcenon/logger_system) | Optional (via `common_system` / `vcpkg` `ecosystem`) | Async structured logging via `ILogger` interface |
| [monitoring_system](https://github.com/kcenon/monitoring_system) | Optional (`KCENON_WITH_MONITORING_SYSTEM=ON`) | Performance metrics, tracing, and health telemetry |

> **Note:** The separate `database_server` repository is archived. Built-in thread-safe `connection_pool` is provided directly in `database_system` (`#568`).

## Dependent Systems

| System | Relationship | How It Uses `database_system` |
|--------|--------------|-------------------------------|
| [messaging_system](https://github.com/kcenon/messaging_system) | Optional | Message persistence and audit logging |
| [pacs_system](https://github.com/kcenon/pacs_system) | Optional | Metadata and storage backend for DICOM medical imaging data |
| [pacs_bridge](https://github.com/kcenon/pacs_bridge) | Optional (integrated mode) | Persistence backend alongside `pacs_system` |
| [dicom_viewer](https://github.com/kcenon/dicom_viewer) | Optional (via `pacs_system`) | Study metadata persistence through `pacs_system` |

## All Ecosystem Systems

| Tier | System | Status | Description | Repository |
|------|--------|--------|-------------|------------|
| 0 | common_system | `active` | C++20: Result<T>, IExecutor, ILogger, IMonitor, DI, EventBus | [Repo](https://github.com/kcenon/common_system) |
| 1 | thread_system | `active` | C++20: Thread pools, DAG scheduler, MPMC lock-free queues | [Repo](https://github.com/kcenon/thread_system) |
| 1 | container_system | `active` | C++20: Value containers, Binary/JSON/XML/MsgPack codecs | [Repo](https://github.com/kcenon/container_system) |
| 2 | logger_system | `active` | C++20: Async logging, encrypted rotating sinks, OTLP | [Repo](https://github.com/kcenon/logger_system) |
| 3 | monitoring_system | `active` | C++20: metric_factory, TLS buffers, tracing, health alerts | [Repo](https://github.com/kcenon/monitoring_system) |
| 3 | **database_system** *(Current)* | `active` | C++20: Unified DAL (PostgreSQL/SQLite/Mongo/Redis), pool | [Repo](https://github.com/kcenon/database_system) |
| 4 | network_system | `active` | C++20: Zero-Asio I/O, OpenSSL 3.5+ TLS, HTTP1-3/QUIC/gRPC | [Repo](https://github.com/kcenon/network_system) |
| 5 | messaging_system | `experimental` | C++20: Pub/sub, task queues, topic routing (ILogger DI) | [Repo](https://github.com/kcenon/messaging_system) |
| 5 | file_trans_system | `active` | C++20: Chunked transfer, LZ4, AES-256-GCM, sliding window | [Repo](https://github.com/kcenon/file_trans_system) |
| 5 | pacs_system | `active` | C++20: DICOM DIMSE, DICOMweb, codecs, WAL storage, XDS | [Repo](https://github.com/kcenon/pacs_system) |
| 6 | pacs_bridge | `active` | C++23: HL7 v2 MLLP / FHIR R4 (Subscription) to MWL/MPPS | [Repo](https://github.com/kcenon/pacs_bridge) |
| 6 | dicom_viewer | `active` | C++23: Crow REST/WS + React 18 viewer, RenderSessionManager | [Repo](https://github.com/kcenon/dicom_viewer) |
| Infra | vcpkg-registry | `active` | C++20: Public custom registry for Core 8 kcenon ports | [Repo](https://github.com/kcenon/vcpkg-registry) |
| Infra | dcmtk-docker | `active` | C++17: Debian trixie + DCMTK 3.6.9 5-service PACS peer | [Repo](https://github.com/kcenon/dcmtk-docker) |

## Ecosystem Overview

See [ECOSYSTEM_OVERVIEW.md](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md) in `common_system` for the complete dependency graph, version compatibility matrix, and vcpkg baseline guide.
