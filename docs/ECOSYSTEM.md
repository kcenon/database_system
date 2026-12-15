# Ecosystem Integration

## Position in kcenon Ecosystem

- **Tier:** 3 (Observability & Data)
- **Lifecycle Status:** `active`
- **Role:** Multi-backend C++20 database abstraction layer supporting PostgreSQL, MySQL, SQLite, MongoDB, and Redis with an ORM framework, immutable query builders, and built-in thread-safe `connection_pool`.

## Dependencies

| System | Requirement | Purpose |
|--------|-------------|---------|
| [common_system](https://github.com/kcenon/common_system) | Required | `Result<T>` error handling, `ILogger` / `IMonitor` shared interfaces |
| [thread_system](https://github.com/kcenon/thread_system) | Optional (`USE_THREAD_SYSTEM`) | Thread pool for asynchronous database operations |
| [container_system](https://github.com/kcenon/container_system) | Optional (`USE_CONTAINER_SYSTEM`) | Type-safe data containers and BLOB serialization |
| [logger_system](https://github.com/kcenon/logger_system) | Optional | Async structured logging via `ILogger` interface |
| [monitoring_system](https://github.com/kcenon/monitoring_system) | Optional (`USE_MONITORING_SYSTEM`) | Performance metrics, tracing, and health telemetry |

> **Note:** The separate `database_server` repository is archived. Built-in thread-safe `connection_pool` is provided directly in `database_system`.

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
| 0 | common_system | `active` | Foundation interfaces, `Result<T>`, DI, resilience | [Repo](https://github.com/kcenon/common_system) |
| 1 | thread_system | `active` | Thread pools, DAG scheduling, lock-free queues | [Repo](https://github.com/kcenon/thread_system) |
| 1 | container_system | `active` | Type-safe containers and serialization | [Repo](https://github.com/kcenon/container_system) |
| 2 | logger_system | `active` | Async logging, pluggable writers, encryption | [Repo](https://github.com/kcenon/logger_system) |
| 3 | monitoring_system | `active` | Metrics, distributed tracing, health monitoring | [Repo](https://github.com/kcenon/monitoring_system) |
| 3 | **database_system** *(Current)* | `active` | Multi-backend DAL (PostgreSQL, MySQL, SQLite, MongoDB, Redis) | [Repo](https://github.com/kcenon/database_system) |
| 4 | network_system | `active` | Zero-Asio C++20 networking (TCP/TLS, UDP/DTLS, QUIC, HTTP/1-3, WebSocket, gRPC) | [Repo](https://github.com/kcenon/network_system) |
| 5 | messaging_system | `experimental` | Pub/sub, request/reply, event streaming, pipelines | [Repo](https://github.com/kcenon/messaging_system) |
| 5 | file_trans_system | `active` | Chunk-based streaming file transfer with LZ4 & AES-256-GCM | [Repo](https://github.com/kcenon/file_trans_system) |
| 5 | pacs_system | `active` | Native C++20 DICOM PACS (DIMSE, DICOMweb, codecs, IHE) | [Repo](https://github.com/kcenon/pacs_system) |
| 6 | pacs_bridge | `active` | HIS/RIS HL7 v2 / FHIR R4 gateway for PACS | [Repo](https://github.com/kcenon/pacs_bridge) |
| 6 | dicom_viewer | `active` | Headless DICOM server + web viewer (3D/MPR, PACS integration) | [Repo](https://github.com/kcenon/dicom_viewer) |
| Infra | vcpkg-registry | `active` | Public vcpkg custom registry for Core 8 packages | [Repo](https://github.com/kcenon/vcpkg-registry) |
| Infra | dcmtk-docker | `active` | Dockerized DCMTK PACS integration test environment | [Repo](https://github.com/kcenon/dcmtk-docker) |

## Ecosystem Overview

See [ECOSYSTEM_OVERVIEW.md](https://github.com/kcenon/common_system/blob/main/docs/ECOSYSTEM_OVERVIEW.md) in `common_system` for the complete dependency graph, version compatibility matrix, and vcpkg baseline guide.
